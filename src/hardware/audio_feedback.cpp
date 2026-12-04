#ifdef FHS_AUDIO_GUITION
#include "audio_feedback.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <esp_log.h>

#include "hardware/pins.h"
#include "services/prefs_store.h"

namespace Audio {
namespace {

constexpr char key[] = "audio_cfg";
constexpr unsigned sampleRate = 16000;
constexpr unsigned frames = 96;
constexpr unsigned dmaBuffers = 3;
constexpr unsigned fadeFrames = 64;
constexpr unsigned queueSize = 4;
constexpr int peak = 12000;

struct Note { uint16_t hz, ms; };
constexpr Note melodies[][3] = {
    {{1800, 20}},
    {{1200, 60}},
    {{1000, 70}, {1800, 70}},
    {{600, 100}, {400, 100}},
    {{800, 60}, {1200, 60}, {1600, 60}},
};
constexpr int16_t sine[] = {
    0, 6393, 12539, 18204, 23170, 27245, 30273, 32137,
    32767, 32137, 30273, 27245, 23170, 18204, 12539, 6393,
    0, -6393, -12539, -18204, -23170, -27245, -30273, -32137,
    -32767, -32137, -30273, -27245, -23170, -18204, -12539, -6393,
};

constexpr uint32_t pack(const Settings& s) {
  return unsigned(s.enabled) | (unsigned(s.touch) << 1) | (unsigned(s.nfc) << 2) |
         (unsigned(s.success) << 3) | (unsigned(s.error) << 4) | (unsigned(s.startup) << 5) |
         (unsigned(s.volume) << 8);
}

std::atomic<uint32_t> config{pack(Settings{})};
std::atomic<bool> unavailable{false};
QueueHandle_t queue = nullptr;
uint8_t lastUid[7]{};
uint8_t lastUidSize = 0;
bool calibrationPending = false;
float calibrationFactor = 0;

unsigned volumeFor(uint32_t bits, Event event) {
  if (!(bits & 1u)) return 0;
  if (event != Event::Test && !(bits & (2u << unsigned(event)))) return 0;
  return std::min<unsigned>(100, (bits >> 8) & 0xffu);
}

esp_err_t openChannel(i2s_chan_handle_t& tx) {
  i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  channel.dma_desc_num = dmaBuffers;
  channel.dma_frame_num = frames;
  channel.auto_clear_after_cb = true;
  const auto err = i2s_new_channel(&channel, &tx, nullptr);
  if (err != ESP_OK) return err;
  i2s_std_config_t standard{};
  standard.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate);
  standard.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                        I2S_SLOT_MODE_STEREO);
  standard.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  standard.gpio_cfg.bclk = static_cast<gpio_num_t>(hw_pins::AUDIO_BCLK);
  standard.gpio_cfg.ws = static_cast<gpio_num_t>(hw_pins::AUDIO_LRCLK);
  standard.gpio_cfg.dout = static_cast<gpio_num_t>(hw_pins::AUDIO_DATA);
  standard.gpio_cfg.din = I2S_GPIO_UNUSED;
  return i2s_channel_init_std_mode(tx, &standard);
}

bool write(i2s_chan_handle_t tx, const int16_t* pcm, unsigned count) {
  const size_t bytes = count * 2 * sizeof(*pcm);
  size_t written = 0;
  return i2s_channel_write(tx, pcm, bytes, &written, 35) == ESP_OK && written == bytes;
}

bool render(i2s_chan_handle_t tx, Event event) {
  int16_t pcm[frames * 2]{};
  // Give the amplifier two silent blocks at startup. Feed several at the end
  // so any queued audio reaches the output before stopping the clocks.
  if (!write(tx, pcm, frames) || !write(tx, pcm, frames)) return false;
  const auto& notes = melodies[unsigned(event == Event::Test ? Event::Startup : event)];
  int last = 0;
  bool muted = false;
  for (const auto& note : notes) {
    if (!note.hz || muted) break;
    const unsigned count = sampleRate * note.ms / 1000;
    const uint32_t step = (uint64_t(note.hz) << 32) / sampleRate;
    uint32_t phase = 0;
    unsigned pos = 0;
    while (pos < count) {
      const unsigned volume = volumeFor(config.load(), event);
      const unsigned chunk = std::min(frames, count - pos);
      if (!volume) {
        for (unsigned i = 0; i < fadeFrames; ++i) {
          const int16_t sample = last * int(fadeFrames - 1 - i) / int(fadeFrames);
          pcm[i * 2] = pcm[i * 2 + 1] = sample;
        }
        if (!write(tx, pcm, fadeFrames)) return false;
        muted = true;
        break;
      }
      for (unsigned i = 0; i < chunk; ++i, ++pos, phase += step) {
        const unsigned ramp = std::min(fadeFrames, std::min(pos, count - 1 - pos));
        const int gain = peak * int(volume * ramp) / (100 * int(fadeFrames));
        last = int(sine[phase >> 27]) * gain / 32768;
        pcm[i * 2] = pcm[i * 2 + 1] = last;
      }
      if (!write(tx, pcm, chunk)) return false;
    }
  }
  memset(pcm, 0, sizeof(pcm));
  for (unsigned i = 0; i <= dmaBuffers; ++i)
    if (!write(tx, pcm, frames)) return false;
  return true;
}

void worker(void* argument) {
  const auto events = static_cast<QueueHandle_t>(argument);
  i2s_chan_handle_t tx = nullptr;
  const auto err = openChannel(tx);
  if (err != ESP_OK) {
    if (tx) i2s_del_channel(tx);
    unavailable.store(true);
    ESP_LOGW("audio", "I2S initialization failed: %s", esp_err_to_name(err));
    vTaskDelete(nullptr);
    return;
  }
  Event event;
  bool reported = false;
  for (;;) {
    if (xQueueReceive(events, &event, portMAX_DELAY) != pdPASS ||
        !volumeFor(config.load(), event)) continue;
    if (i2s_channel_enable(tx) == ESP_OK) {
      const bool ok = render(tx, event);
      const bool stopped = i2s_channel_disable(tx) == ESP_OK;
      if (ok && stopped) continue;
    }
    if (!reported) {
      reported = true;
      ESP_LOGW("audio", "I2S playback interrupted");
    }
  }
}

}  // namespace

Settings settings() {
  const uint32_t bits = config.load();
  return {bool(bits & 1), bool(bits & 2), bool(bits & 4), bool(bits & 8),
          bool(bits & 16), bool(bits & 32), uint8_t(std::min<unsigned>(100, (bits >> 8) & 0xffu))};
}

bool save(const Settings& next) {
  if (next.volume > 100) return false;
  const auto bits = pack(next);
  if (bits == config.load()) return true;
  if (!prefsPutUInt(key, bits)) return false;
  config.store(bits);
  if (queue && (!next.enabled || !next.volume)) xQueueReset(queue);
  return true;
}

void begin() {
  config.store(prefsGetUInt(key, pack(Settings{})));
  play(Event::Startup);
}

bool play(Event event) {
  if (!volumeFor(config.load(), event) || unavailable.load()) return false;
  if (!queue) {
    queue = xQueueCreate(queueSize, sizeof(Event));
    if (!queue) return false;
    if (xTaskCreate(worker, "audio", 3072, queue, tskIDLE_PRIORITY + 1, nullptr) != pdPASS) {
      vQueueDelete(queue);
      queue = nullptr;
      return false;
    }
  }
  // A rapid run of taps must leave room for confirmations.
  if (event == Event::Touch && uxQueueMessagesWaiting(queue)) return false;
  return xQueueSend(queue, &event, 0) == pdPASS;
}

void tagSeen(const uint8_t* uid, uint8_t size) {
  if (size != 4 && size != 7) return;
  if (size == lastUidSize && !memcmp(lastUid, uid, size)) return;
  memcpy(lastUid, uid, size);
  lastUidSize = size;
  play(Event::Nfc);
}

void tagRemoved() { lastUidSize = 0; }

void calibrationSaved(float factor) {
  const auto bits = config.load();
  if (!volumeFor(bits, Event::Success) && !volumeFor(bits, Event::Error)) return;
  calibrationFactor = factor;
  calibrationPending = true;
}

void tick() {
  if (!calibrationPending) return;
  calibrationPending = false;
  result(prefsGetFloat("cal_factor", 0.0f) == calibrationFactor);
}

}  // namespace Audio
#endif
