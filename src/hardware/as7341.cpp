#include "as7341.h"
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <Arduino.h>
#include <Wire.h>
#include "app/app_state.h"

namespace Spectrum {
namespace {
constexpr uint8_t address = 0x39, enable = 0x80, bank = 0xA9;
// AS7341 channel routing for the two six-ADC passes, per the ams/Adafruit
// reference configuration (Adafruit_AS7341, setup_F1F4/F5F8_Clear_NIR).
constexpr uint8_t mux[2][20] = {
  {0x30,1,0,0,0,0x42,0,0,0x50,0,0,0,0x20,4,0,0x30,1,0x50,0,6},
  {0,0,0,0x40,2,0,0x10,3,0x50,0x10,3,0,0,0,0x24,0,0,0x50,0,6}
};
Reading result;
enum class Step { Idle, Power, Timing, Gain, Lamp, Route, Mux, Sample, Stop };
Step step = Step::Idle;
uint32_t due = 0, deadline = 0, began = 0;
uint8_t gainCode = 0, integration = 0, led = 0, pass = 0;
bool lampMayBeOn = false;

bool write(uint8_t reg, const uint8_t* bytes, size_t count) {
  I2C_EXT.beginTransmission(address);
  I2C_EXT.write(reg);
  I2C_EXT.write(bytes, count);
  return I2C_EXT.endTransmission() == 0;
}
bool put(uint8_t reg, uint8_t value) { return write(reg, &value, 1); }
bool read(uint8_t reg, uint8_t* bytes, uint8_t count) {
  I2C_EXT.beginTransmission(address);
  I2C_EXT.write(reg);
  if (I2C_EXT.endTransmission(false) != 0 || I2C_EXT.requestFrom(address, count) != count)
    return false;
  for (uint8_t i = 0; i < count; ++i) bytes[i] = I2C_EXT.read();
  return true;
}
bool lamp(uint8_t value) {
  if (!put(bank, 0x10)) return false;
  const bool written = put(0x74, value);
  const bool selected = put(0x70, value ? 0x08 : 0);
  const bool restored = put(bank, 0);
  return written && selected && restored;
}
void finish(const char* status, bool valid, bool lost) {
  const bool lampOff = !lampMayBeOn || lamp(0);
  const bool stopped = put(enable, 0);
  lampMayBeOn = !lampOff;
  result.ledUnconfirmed = !lampOff;
  result.valid = valid && lampOff && stopped;
  result.present = !lost && stopped && lampOff;
  result.status = !lampOff ? "lamp" : !stopped ? "bus" : status;
  result.elapsed = millis() - began;
  result.busy = false;
  step = Step::Idle;
  due = millis() + 5000;
}
}

const Reading& reading() { return result; }
bool start(int gain, int ms, int current, bool light) {
  if (!result.present || result.busy || !settingsValid(gain, ms, current)) return false;
  result.busy = true;
  result.valid = false;
  result.status = "busy";
  result.saturated = 0;
  result.elapsed = 0;
  gainCode = gain;
  integration = ms;
  led = light ? 0x80 | ((current - 4) / 2) : 0;
  pass = 0;
  began = due = millis();
  step = Step::Power;
  return true;
}
void cancel() {
  if (result.busy) finish("cancelled", false, false);
}
void tick() {
  const uint32_t now = millis();
  if (int32_t(now - due) < 0) return;
  due = now + 2;
  uint8_t value;
  bool ok = true;
  switch (step) {
    case Step::Idle:
      due = now + 5000;
      if (!read(0x92, &value, 1) || (value >> 2) != 0x09) {
        result.present = result.valid = false;
        if (!result.ledUnconfirmed) result.status = "missing";
      } else if (!result.present) {
        const bool off = lamp(0);
        const bool stopped = put(enable, 0);
        result.present = off && stopped;
        result.ledUnconfirmed = lampMayBeOn = !off;
        result.status = !off ? "lamp" : stopped ? "ready" : "bus";
      }
      return;
    case Step::Power:
      ok = put(enable, 1);
      due = now + 3;
      step = Step::Timing;
      break;
    case Step::Timing: {
      result.ceiling = (uint32_t(integration) * 100000 + 139) / 278;
      const uint16_t astep = result.ceiling - 1;
      const uint8_t timing[] = {uint8_t(astep), uint8_t(astep >> 8)};
      ok = put(0x81, 0) && write(0xCA, timing, sizeof timing);
      step = Step::Gain;
      break;
    }
    case Step::Gain:
      ok = put(0xAA, gainCode);
      step = Step::Lamp;
      break;
    case Step::Lamp:
      lampMayBeOn = led != 0;
      ok = !led || lamp(led);
      step = Step::Route;
      break;
    case Step::Route:
      ok = put(enable, 1) && put(0xAF, 0x10) &&
           write(0x00, mux[pass], sizeof mux[pass]) && put(enable, 0x11);
      deadline = millis() + 35;
      step = Step::Mux;
      break;
    case Step::Mux:
      ok = read(enable, &value, 1);
      if (ok && !(value & 0x10)) {
        ok = put(enable, 3);
        due = millis() + integration;
        deadline = due + 60;
        step = Step::Sample;
      } else if (ok && int32_t(now - deadline) >= 0) {
        finish("timeout", false, false);
        return;
      }
      break;
    case Step::Sample:
      ok = read(0xA3, &value, 1);
      if (ok && (value & 0x40)) {
        uint8_t data[13];
        ok = read(0x94, data, sizeof data);
        if (!ok) break;
        for (int i = 0; i < 6; ++i) {
          const uint16_t count = data[1 + i * 2] | (uint16_t(data[2 + i * 2]) << 8);
          const int channel = i < 4 ? pass * 4 + i : i + 4;
          if (pass || i < 4) result.channels[channel] = count;
          if (count >= result.ceiling || (data[0] & 0x80))
            result.saturated |= 1u << channel;
        }
        step = pass++ ? Step::Stop : Step::Route;
      } else if (ok && int32_t(now - deadline) >= 0) {
        finish("timeout", false, false);
        return;
      }
      break;
    case Step::Stop:
      finish("complete", true, false);
      return;
  }
  if (!ok) finish("bus", false, true);
}
}
#endif
