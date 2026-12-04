#include "scale.h"

#include <Adafruit_NAU7802.h>

#include "app_config.h"

static Adafruit_NAU7802 nau;
// Kept so the address can be probed without the caller handing the bus in
// again - see scaleHardwarePresent().
static TwoWire* nau_wire = nullptr;

// Give up on the internal calibration after roughly three seconds. This used
// to retry forever, which hung the whole boot on a defective load cell or a
// loose cable: no display, no WiFi, no web interface, nothing but a device that
// looks dead. Returning false instead lets app_boot.cpp carry on without the
// scale, so display, NFC and the filament manager still work and the red SCL!
// in the header says what is wrong. Do not turn this back into a bare while.
#define CAL_BUDGET_MS  3000
#define CAL_RETRY_DELAY_MS 100

static bool readRegister(uint8_t address, uint8_t* data, uint8_t size) {
  if (!nau_wire) return false;
  nau_wire->beginTransmission(I2C_ADDR_NAU7802);
  nau_wire->write(address);
  if (nau_wire->endTransmission(false) != 0) return false;
  if (nau_wire->requestFrom(uint8_t(I2C_ADDR_NAU7802), size) != size) return false;
  for (uint8_t i = 0; i < size; ++i) data[i] = nau_wire->read();
  return true;
}

static bool calibrateInternal(unsigned long began, void (*wait)()) {
  // CTRL2: CALMOD=00 (internal), CALS=1 starts calibration, CAL_ERR=1
  // reports failure. The chip clears CALS on completion.
  constexpr uint8_t ctrl2 = 0x02, start = 0x04, error = 0x08;
  uint8_t reg;
  if (!readRegister(ctrl2, &reg, 1)) return false;
  nau_wire->beginTransmission(I2C_ADDR_NAU7802);
  nau_wire->write(ctrl2);
  nau_wire->write(uint8_t((reg & ~0x03u) | start));
  if (nau_wire->endTransmission() != 0) return false;
  do {
    if (!readRegister(ctrl2, &reg, 1)) return false;
    if (!(reg & start)) return !(reg & error);
    if (wait) wait();
    else delay(10);
  } while (millis() - began < CAL_BUDGET_MS);
  return false;
}

bool scaleHardwareBegin(TwoWire* wire, void (*calibration_wait_cb)()) {
  nau_wire = wire;

  // Asked separately so the two failure modes can be told apart. begin() also
  // returns false for a chip that answers and then refuses to start, and the
  // caller prints a different line for each.
  if (!scaleHardwarePresent()) {
    Serial.printf("NAU7802 does not acknowledge 0x%02X\n", I2C_ADDR_NAU7802);
    return false;
  }
  if (!nau.begin(wire)) {
    Serial.println("NAU7802 answered but would not start");
    return false;
  }

  if (!nau.setLDO(NAU7802_3V0) || !nau.setGain(NAU7802_GAIN_128) ||
      !nau.setRate(NAU7802_RATE_10SPS)) return false;
  delay(300);
  const auto started = millis();
  while (millis() - started < CAL_BUDGET_MS) {
    if (calibrateInternal(started, calibration_wait_cb)) return true;
    if (calibration_wait_cb) {
      calibration_wait_cb();
    } else {
      Serial.println("Calibrate retry...");
      delay(CAL_RETRY_DELAY_MS);
    }
  }
  Serial.println("NAU7802 calibration timed out");
  return false;
}

bool scaleHardwarePresent() {
  if (!nau_wire) return false;
  nau_wire->beginTransmission(I2C_ADDR_NAU7802);
  return nau_wire->endTransmission() == 0;
}

// True once the ADC has finished a new conversion. Reading without checking
// returns the previous sample again, which then enters the moving average a
// second time and weights it twice.
//
// The presence probe comes first. Without it this answers true for a chip that
// is not on the bus at all, because the failed register read is all ones and
// the conversion ready bit is one of them.
bool scaleHardwareAvailable() {
  uint8_t power;
  return readRegister(0x00, &power, 1) && (power & 0x20);
}

int32_t scaleHardwareReadRaw() {
  int32_t raw;
  return scaleHardwareReadRaw(raw) ? raw : -1;
}

bool scaleHardwareReadRaw(int32_t& raw) {
  uint8_t data[3];
  if (!readRegister(0x12, data, sizeof(data))) return false;
  raw = (int32_t(data[0]) << 16) | (int32_t(data[1]) << 8) | data[2];
  if (raw & 0x800000) raw -= 0x1000000;
  return true;
}
