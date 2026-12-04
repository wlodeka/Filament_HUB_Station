#ifdef SPOOLMANSCALE_GUITION

#include "display_guition.h"
#include "pins.h"

#include <Arduino.h>
#include <Wire.h>
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>

static constexpr int PANEL_WIDTH = 320;
static constexpr int PANEL_HEIGHT = 480;
static constexpr int LCD_CLOCK_HZ = 20000000;
static constexpr uint8_t TOUCH_ADDRESS = 0x3B;
static constexpr size_t FRAME_BYTES = PANEL_WIDTH * PANEL_HEIGHT * sizeof(uint16_t);

static Arduino_ESP32QSPI bus(hw_pins::LCD_CS, hw_pins::LCD_SCK, hw_pins::LCD_D0,
                            hw_pins::LCD_D1, hw_pins::LCD_D2, hw_pins::LCD_D3);
static Arduino_AXS15231B panel(&bus, GFX_NOT_DEFINED, 0, false,
                               PANEL_WIDTH, PANEL_HEIGHT, 0, 0, 0, 0);
static uint16_t* frame = nullptr;
static bool touchBusReady = false;

bool guitionDisplayBegin() {
  frame = static_cast<uint16_t*>(heap_caps_calloc(
      1, FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!frame) {
    Serial.printf("GUITION LCD: cannot allocate %u bytes in PSRAM\n", (unsigned)FRAME_BYTES);
    return false;
  }
  if (!panel.begin(LCD_CLOCK_HZ)) {
    Serial.println("GUITION LCD: AXS15231B QSPI initialization failed");
    return false;
  }
  bus.sendCommand(0x29);  // DISPON after the panel's initialization sequence
  guitionDisplayPresent();
  if (!ledcAttach(hw_pins::LCD_BACKLIGHT, 5000, 8)) {
    Serial.println("GUITION LCD: backlight PWM initialization failed");
    return false;
  }
  Serial.printf("GUITION LCD: AXS15231B QSPI %d Hz, RGB565 %u bytes in PSRAM\n",
                LCD_CLOCK_HZ, (unsigned)FRAME_BYTES);

  touchBusReady = Wire.begin(hw_pins::TOUCH_SDA, hw_pins::TOUCH_SCL, 400000);
  if (touchBusReady) {
    Wire.setTimeOut(20);
    Wire.beginTransmission(TOUCH_ADDRESS);
    touchBusReady = Wire.endTransmission() == 0;
  }
  Serial.printf("GUITION touch: I2C0 SDA=%d SCL=%d addr=0x%02X %s\n",
                hw_pins::TOUCH_SDA, hw_pins::TOUCH_SCL, TOUCH_ADDRESS,
                touchBusReady ? "acknowledged" : "unavailable");
  return true;
}

void guitionDisplayFill(int x, int y, int width, int height, const lv_color_t* pixels) {
  // Keep the panel in portrait and rotate updates from LVGL's 480x320 space.
  for (int row = 0; row < height; ++row) {
    const int panelX = PANEL_WIDTH - 1 - (y + row);
    for (int col = 0; col < width; ++col) {
      frame[(x + col) * PANEL_WIDTH + panelX] = pixels++->full;
    }
  }
}

void guitionDisplayPresent() {
  // In QSPI the panel expects a write from the top of the frame.
  const uint32_t start = micros();
  panel.draw16bitRGBBitmap(0, 0, frame, PANEL_WIDTH, PANEL_HEIGHT);
  static uint8_t measuredFrames = 0;
  if (measuredFrames < 3) {
    ++measuredFrames;
    Serial.printf("GUITION LCD: frame %u transfer %lu us\n",
                  measuredFrames, (unsigned long)(micros() - start));
  }
}

uint8_t guitionDisplayReadTouch(uint16_t& x, uint16_t& y) {
  if (!touchBusReady) return 0;

  // AXS reports two header bytes followed by six bytes for each point.
  uint8_t data[14];
  const uint8_t command[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, sizeof(data)};
  Wire.beginTransmission(TOUCH_ADDRESS);
  Wire.write(command, sizeof(command));
  if (Wire.endTransmission() != 0) return 0;
  const size_t received = Wire.requestFrom(TOUCH_ADDRESS, sizeof(data));
  if (received < 8 || Wire.readBytes(data, received) != received) return 0;
  const uint8_t points = data[1];
  if (points == 0 || points > 2 || received < 2 + 6u * points) return 0;

  const uint16_t rawX = ((data[2] & 0x0F) << 8) | data[3];
  const uint16_t rawY = ((data[4] & 0x0F) << 8) | data[5];
  if (rawX >= PANEL_WIDTH || rawY >= PANEL_HEIGHT) return 0;
  x = rawY;
  y = PANEL_WIDTH - 1 - rawX;
  return points;
}

void guitionDisplaySetBrightness(uint8_t brightness) {
  ledcWrite(hw_pins::LCD_BACKLIGHT, brightness);
}

#endif
