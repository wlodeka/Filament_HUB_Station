#pragma once
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include "optical_model.h"
#include "hsv_correction.h"

namespace Color {
struct Result {
  const char* status = "Ready";
  uint32_t id = 0;
  Optical::Channels raw{};
  uint8_t rgb[3]{};
  char hex[7]{};
  uint8_t originalRgb[3]{};
  char originalHex[7]{};
  bool rawValid = false;
};
struct Measurement {
  Result result;
  Optical::Calibration calibration;
  Optical::ColorProfile correction;
  uint32_t uptimeMs = 0;
  uint32_t elapsedMs = 0;
  uint8_t baseRgb[3]{};
  char baseHex[7]{};
  Optical::RgbClipping originalClipping{};
  Optical::HsvClipping baseClipping;
  Optical::HsvClipping detailClipping;
  char manualLcdHex[7]{};
  char manualWebHex[7]{};
};
const Result& result();
const Measurement& lastMeasurement();
enum class ManualSource { Lcd, Web };
bool noteManualColor(uint32_t id, const char* hex, ManualSource source);
Optical::Profile profile();
bool calibrated();
bool calibrating();
bool busy();
Optical::Correction correction();
Optical::ColorProfile colorProfile();
uint32_t correctionRevision();
const char* correctionStatus();
bool setCorrection(Optical::Correction value);
bool setColorProfile(Optical::ColorProfile value, uint32_t expectedRevision = UINT32_MAX);
uint32_t measure();
uint32_t beginCalibration();
int calibrationStage(uint32_t token);
uint32_t capture(uint32_t token);
void discard(uint32_t token);
void cancelCalibration(uint32_t token);
uint32_t configure(Optical::Profile profile, bool reset = false);
void cancel();
bool cancelMeasurement(uint32_t id);
void tick();
}
#endif
