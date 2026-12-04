#include "optical_color.h"
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include "hardware/as7341.h"
#include "filament_color_edit.h"
#include "services/prefs_store.h"
#include <cstring>

namespace Color {
namespace {
constexpr char key[] = "optical_v1";
constexpr char correctionKey[] = "optical_hsv";
constexpr char profileKey[] = "optical_c4";
Optical::ColorProfile adjustment, queuedAdjustment;
bool saveAdjustment;
uint32_t adjustmentRevision;
uint32_t cancelId;
const char* adjustmentStatus = "";
Optical::Calibration current, draft, pending;
Optical::Channels samples[3]{};
Result latest;
Measurement measurement;
enum class Job { Idle, Measure, Reference, Save };
Job job = Job::Idle;
uint32_t serial, session, expiry, started, cancelSession;
unsigned sample, stage;
bool inProgress, loaded;

uint32_t request(Job type) {
  latest = Result{};
  latest.status = "Working…";
  latest.id = ++serial;
  started = millis();
  job = type;
  sample = 0;
  inProgress = false;
  return latest.id;
}
void done(const char* status) {
  latest.status = status;
  job = Job::Idle;
  inProgress = false;
}
void adjustResult(Optical::HsvClipping* detailClipping = nullptr) {
  if (!latest.originalHex[0]) return;
  Optical::correctProfile(latest.originalRgb, adjustment, latest.rgb, detailClipping);
  Optical::hex(latest.rgb, latest.hex);
}
void aggregate() {
  for (unsigned i = 0; i < 10; ++i) {
    uint16_t values[] = {samples[0][i], samples[1][i], samples[2][i]};
    std::sort(values, values + 3);
    latest.raw[i] = values[1];
    if (job == Job::Reference && unsigned(values[2] - values[0]) > std::max(12u, unsigned(values[1]) * 15 / 100)) {
      done("Reference moved or readings varied");
      return;
    }
  }
  latest.rawValid = true;
  if (job == Job::Measure) {
    measurement = {};
    measurement.calibration = current;
    measurement.correction = adjustment;
    measurement.uptimeMs = millis();
    measurement.elapsedMs = measurement.uptimeMs - started;
    if (Optical::convert(current, latest.raw, latest.originalRgb, &measurement.originalClipping)) {
      Optical::hex(latest.originalRgb, latest.originalHex);
      Optical::correctRgb(latest.originalRgb, adjustment.base, measurement.baseRgb, &measurement.baseClipping);
      Optical::hex(measurement.baseRgb, measurement.baseHex);
      adjustResult(&measurement.detailClipping);
      done("Color measured");
    } else done("Optical calibration required");
    measurement.result = latest;
    return;
  }
  memcpy(draft.reference[stage], latest.raw, sizeof latest.raw);
  if (!Optical::referenceValid(draft, stage)) { done("Reference rejected. Check the sample"); return; }
  if (++stage < 3) { done("Reference captured"); return; }
  draft.valid = true;
  pending = draft;
  job = Job::Save;
}
// Keep the beta.4 record format while avoiding target-specific printf/scanf
// handling of long long, field widths and %n.
bool readHex(const char* text, unsigned length, uint64_t& value) {
  value = 0;
  for (unsigned i=0; i<length; ++i) {
    const char c = text[i];
    unsigned digit;
    if (c >= '0' && c <= '9') digit = c-'0';
    else if (c >= 'A' && c <= 'F') digit = c-'A'+10;
    else if (c >= 'a' && c <= 'f') digit = c-'a'+10;
    else return false;
    value = (value<<4) | digit;
  }
  return true;
}
void writeHex(char* text, unsigned length, uint64_t value) {
  while (length) {
    text[--length] = "0123456789ABCDEF"[value&15];
    value >>= 4;
  }
}
}

const Result& result() { return latest; }
const Measurement& lastMeasurement() { return measurement; }
bool noteManualColor(uint32_t id, const char* hex, ManualSource source) {
  if (!id || id != latest.id || id != measurement.result.id || !latest.hex[0] ||
      !FilamentColorEdit::validHex(hex)) return false;
  auto& color = source == ManualSource::Lcd ? measurement.manualLcdHex : measurement.manualWebHex;
  memcpy(color, hex, sizeof color);
  return true;
}
Optical::Profile profile() { return current.profile; }
bool calibrated() { return current.valid; }
bool calibrating() { return session && stage<3 && int32_t(millis()-expiry)<0; }
bool busy() { return job != Job::Idle || saveAdjustment; }
Optical::Correction correction() { return adjustment.base; }
Optical::ColorProfile colorProfile() { return adjustment; }
uint32_t correctionRevision() { return adjustmentRevision; }
const char* correctionStatus() { return adjustmentStatus; }
bool setCorrection(Optical::Correction value) {
  return setColorProfile({value,adjustment.detail});
}
bool setColorProfile(Optical::ColorProfile value, uint32_t expectedRevision) {
  if ((expectedRevision != UINT32_MAX && expectedRevision != adjustmentRevision) ||
      busy() || Spectrum::reading().busy || !Optical::correctionValid(value.base) ||
      !Optical::detailValid(value.detail)) return false;
  queuedAdjustment = value;
  saveAdjustment = true;
  return true;
}
uint32_t measure() {
  if (!Spectrum::reading().present || Spectrum::reading().busy || busy()) return 0;
  return request(Job::Measure);
}
uint32_t beginCalibration() {
  if (!Spectrum::reading().present || Spectrum::reading().busy || busy() ||
      (session && stage < 3)) return 0;
  draft = Optical::Calibration{};
  draft.profile = current.profile;
  stage = 0;
  expiry = millis() + 300000;
  return session = ++serial;
}
int calibrationStage(uint32_t token) { return token && token == session ? int(stage) : -1; }
uint32_t capture(uint32_t token) {
  if (!Spectrum::reading().present || Spectrum::reading().busy || busy() ||
      calibrationStage(token) < 0 || stage >= 3) return 0;
  expiry = millis() + 300000;
  return request(Job::Reference);
}
void discard(uint32_t token) {
  if (token && token == session && !busy()) session = 0;
}
void cancelCalibration(uint32_t token) {
  if (token && token == session && (stage < 3 || job == Job::Save)) cancelSession = token;
}
uint32_t configure(Optical::Profile profile, bool reset) {
  if (busy() || Spectrum::reading().busy || !Optical::profileValid(profile)) return 0;
  if (!reset && profile == current.profile) return 0;
  pending = Optical::Calibration{};
  pending.profile = reset ? Optical::Profile{} : profile;
  session = 0;
  return request(Job::Save);
}
void cancel() {
  saveAdjustment = false;
  if (!busy()) return;
  if (inProgress) Spectrum::cancel();
  if (stage == 3 && session) stage = 2;
  done("Measurement cancelled");
}
bool cancelMeasurement(uint32_t id) {
  if (!id || job != Job::Measure || id != latest.id) return false;
  cancelId = id;
  return true;
}
void tick() {
  if (!loaded) {
    const String stored = prefsGetString(key);
    Optical::decode(stored.c_str(), stored.length(), current);
    adjustment.base = Optical::unpackCorrection(prefsGetUInt(correctionKey, 0));
    const String encoded = prefsGetString(profileKey);
    uint64_t base=0, detail=0;
    const char* format = encoded.c_str();
    if (encoded.length()==20 && format[0]=='4' && format[1]==':' && format[10]==':' &&
        readHex(format+2,8,base) && readHex(format+11,9,detail) &&
        (base & 0xFFFC0000u)==0xC2000000u && Optical::detailValid(Optical::unpackDetail(detail))) {
      const auto setting = Optical::unpackCorrection(uint32_t(base));
      if (Optical::packCorrection(setting)==base)
        adjustment={setting,Optical::unpackDetail(detail)};
    }
    loaded = true;
  }
  if (cancelSession) {
    if (cancelSession == session) {
      if (job == Job::Reference || (job == Job::Save && stage == 3)) cancel();
      session = 0;
    }
    cancelSession = 0;
  }
  if (cancelId) {
    if (job == Job::Measure && latest.id == cancelId) cancel();
    cancelId = 0;
  }
  if (saveAdjustment) {
    saveAdjustment = false;
    char encoded[] = "4:00000000:000000000";
    writeHex(encoded+2,8,Optical::packCorrection(queuedAdjustment.base));
    writeHex(encoded+11,9,Optical::packDetail(queuedAdjustment.detail));
    if (prefsPutString(profileKey, encoded)) {
      adjustment = queuedAdjustment;
      adjustResult();
      adjustmentStatus = "Color correction saved";
    } else adjustmentStatus = "Color correction could not be saved";
    ++adjustmentRevision;
    return;
  }
  if (!busy()) {
    if (session && int32_t(millis() - expiry) >= 0) session = 0;
    if (!Spectrum::reading().present) latest.hex[0] = latest.originalHex[0] = 0;
    return;
  }
  if (job == Job::Save) {
    char encoded[Optical::encodedSize];
    Optical::encode(pending, encoded);
    if (!prefsPutString(key, encoded)) {
      if (stage == 3 && session) stage = 2;
      done("Optical settings could not be saved");
      return;
    }
    current = pending;
    done(current.valid ? "Optical calibration saved" : "Optical calibration required");
    return;
  }
  const auto& r = Spectrum::reading();
  if (!inProgress) {
    const auto p = current.profile;
    inProgress = Spectrum::start(p.gain, p.ms, p.current, true);
    if (!inProgress) done("Sensor unavailable");
    return;
  }
  if (r.busy) return;
  inProgress = false;
  if (!r.valid) { done(r.ledUnconfirmed ? "LED shutdown unconfirmed" : "Spectral measurement failed"); return; }
  if (r.saturated) { done("Spectrum saturated. Lower gain or exposure"); return; }
  if (!Optical::signalValid(r.channels, current.profile)) { done("Insufficient optical signal"); return; }
  memcpy(samples[sample], r.channels, sizeof r.channels);
  if (++sample == 3) aggregate();
}
}
#endif
