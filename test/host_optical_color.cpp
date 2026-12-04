// Link with optical_color.cpp and host stubs for Arduino and prefs_store.
#include "hardware/as7341.h"
#include "services/optical_color.h"
#include "services/prefs_store.h"
#include <cassert>
#include <cstring>
#include <string>

namespace {
uint32_t clockMs;
std::string stored;
std::string storedProfile;
unsigned writes;
bool failStore;
uint32_t storedCorrection;
bool failCorrection;
unsigned starts;
Spectrum::Reading device;
constexpr Optical::Channels empty = {21,81,61,114,474,451,212,101,514,34};
constexpr Optical::Channels white = {269,1191,928,1692,7292,6952,3437,1821,11089,964};
// Synthetic black can reflect less than the lit empty chamber.
constexpr Optical::Channels black = {14,43,32,62,206,195,118,63,319,20};
constexpr Optical::Channels red = {69,112,102,152,1882,2988,2119,1114,3538,283};
constexpr Optical::Channels blue = {79,506,281,457,1166,1061,459,415,1864,119};
constexpr Optical::Channels yellow = {71,207,227,566,2875,2975,1300,674,3530,227};
Optical::Calibration references() {
  Optical::Calibration c;
  c.valid = true;
  std::memcpy(c.reference[0],empty,sizeof empty);
  std::memcpy(c.reference[1],white,sizeof white);
  std::memcpy(c.reference[2],black,sizeof black);
  return c;
}
void series(const Optical::Channels& input, bool unstable = false) {
  for (int i=0;i<3;++i) {
    Color::tick();
    assert(device.busy && Color::busy());
    std::memcpy(device.channels,input,sizeof input);
    if (unstable && i==1) device.channels[5] += 1800;
    device.busy = false;
    device.valid = true;
    clockMs += 101;
    Color::tick();
  }
}
}

unsigned long millis() { return clockMs; }
String prefsGetString(const char* key,const char*) {
  if (!std::strcmp(key,"optical_c4")) return String(storedProfile.c_str());
  assert(!std::strcmp(key,"optical_v1"));
  return String(stored.c_str());
}
bool prefsPutString(const char* key,const char* value) {
  if (!std::strcmp(key,"optical_c4")) {
    if(failCorrection) return false;
    storedProfile=value;
    return true;
  }
  assert(!std::strcmp(key,"optical_v1"));
  if (failStore) return false;
  stored = value;
  ++writes;
  return true;
}
uint32_t prefsGetUInt(const char* key,uint32_t fallback) {
  assert(!std::strcmp(key,"optical_hsv"));
  return storedCorrection ? storedCorrection : fallback;
}
bool prefsPutUInt(const char* key,uint32_t value) {
  assert(!std::strcmp(key,"optical_hsv"));
  if (failCorrection) return false;
  storedCorrection = value;
  return true;
}
namespace Spectrum {
const Reading& reading() { return device; }
bool start(int gain,int ms,int current,bool light) {
  assert(settingsValid(gain,ms,current) && light);
  if (!device.present || device.busy) return false;
  device.busy = true;
  device.valid = false;
  ++starts;
  return true;
}
void cancel() { device.busy = false; device.valid = false; }
}

int main(int argc,char** argv) {
  const auto calibration = references();
  uint8_t rgb[3];
  char hex[7];
  char encoded[Optical::encodedSize];
  Optical::encode(calibration,encoded);
  Optical::Calibration unpacked;
  assert(Optical::decode(encoded,sizeof encoded-1,unpacked) && unpacked.valid);
  assert(!Optical::decode(encoded,sizeof encoded-2,unpacked));
  assert(Optical::convert(calibration,white,rgb));
  Optical::hex(rgb,hex);
  assert(!std::strcmp(hex,"FFFFFF"));
  assert(Optical::convert(calibration,black,rgb));
  Optical::hex(rgb,hex);
  assert(!std::strcmp(hex,"000000"));
  Optical::Channels gray;
  for (int i=0;i<10;++i) gray[i] = black[i]+(white[i]-black[i])/4;
  assert(Optical::convert(calibration,gray,rgb));
  assert(rgb[0]>=135 && rgb[0]<=140 && rgb[0]==rgb[1] && rgb[1]==rgb[2]);
  assert(Optical::convert(calibration,red,rgb) && rgb[0]>rgb[1] && rgb[0]>rgb[2]);
  assert(Optical::convert(calibration,blue,rgb) && rgb[2]>rgb[0] && rgb[2]>rgb[1]);
  assert(Optical::convert(calibration,yellow,rgb) && rgb[0]>rgb[2] && rgb[1]>rgb[2]);
  const Optical::Channels outOfGamut = {14,43,32,62,206,17000,118,63,319,20};
  Optical::RgbClipping clipping{};
  assert(Optical::convert(calibration,outOfGamut,rgb,&clipping));
  assert(rgb[0]==255 && clipping[0]==Optical::ChannelClipping::High);
  assert(clipping[1]==Optical::ChannelClipping::None);
  assert(rgb[2]==0 && clipping[2]==Optical::ChannelClipping::Low);
  Optical::Channels invalid{};
  assert(!Optical::convert(calibration,invalid,rgb));
  invalid[8]=Optical::ceiling(calibration.profile);
  assert(!Optical::convert(calibration,invalid,rgb));
  if (argc>1) {
    stored = encoded;
    storedCorrection = Optical::packCorrection({175,-20,false,125});
    if(argc>2 && !strcmp(argv[2],"legacy")) {
      storedCorrection=0xC10000u | (10u<<8) | 175u;
    } else if (argc>2 && !strcmp(argv[2],"corrupt")) {
      storedProfile="4:C2016201:9141DE042";
    } else if(argc>2) {
      auto d=Optical::DetailCorrection{};
      d.enabled=true; d.blue=110;
      char packed[21];
      std::snprintf(packed,sizeof packed,"4:%08lX:%09llX",
                    (unsigned long)Optical::packCorrection({180,-12,true,105}),
                    (unsigned long long)Optical::packDetail(d));
      storedProfile=packed;
    }
  }
  Color::tick();
  assert(Color::calibrated()==(argc>1));
  assert(!Color::measure());
  device.present = true;
  if (argc>1) {
    if(argc>2 && !strcmp(argv[2],"c4")) assert(Color::colorProfile().detail.enabled && Color::colorProfile().detail.blue==110 &&
                     Color::correction().saturation==180 && Color::correction().brightness==105);
    else assert(!Color::correction().enabled && Color::correction().saturation==175 &&
           Color::correction().hue==-20 && Color::correction().brightness==(argc>2 && !strcmp(argv[2],"legacy")?100:125) &&
           !Color::colorProfile().detail.enabled);
    assert(Color::measure()); series(white);
    assert(!std::strcmp(Color::result().hex,"FFFFFF") && writes==0);
    return 0;
  }
  assert(Color::measure()); series(red);
  assert(Color::result().rawValid && !Color::result().hex[0] && writes==0);
  const auto token = Color::beginCalibration();
  assert(token && !Color::beginCalibration() && !Color::capture(token+1));
  assert(Color::capture(token)); series(empty);
  assert(Color::calibrationStage(token)==1);
  assert(Color::capture(token)); series(white,true);
  assert(Color::calibrationStage(token)==1);
  assert(Color::capture(token)); series(white);
  assert(Color::calibrationStage(token)==2);
  assert(Color::capture(token)); series(white);
  assert(Color::calibrationStage(token)==2 && writes==0);
  assert(Color::capture(token)); series(black); failStore=true; Color::tick();
  assert(Color::calibrationStage(token)==2 && !Color::calibrated());
  assert(Color::capture(token)); series(black); failStore=false; Color::tick();
  assert(Color::calibrated() && stored==encoded && writes==1);
  auto job = Color::measure();
  series(blue);
  assert(Color::result().id==job && Color::result().hex[0]);
  const auto snapshot=Color::lastMeasurement();
  assert(snapshot.result.id==job && snapshot.calibration.valid && snapshot.result.rawValid);
  assert(!std::memcmp(snapshot.result.raw,blue,sizeof blue) && snapshot.elapsedMs==303);
  assert(!std::strcmp(snapshot.result.hex,snapshot.baseHex) && snapshot.correction.base.saturation==200);
  assert(Optical::convert(calibration,blue,rgb,&clipping));
  assert(!std::memcmp(snapshot.originalClipping,clipping,sizeof clipping));
  assert(!snapshot.detailClipping.saturation && !snapshot.detailClipping.value);
  assert(Color::noteManualColor(job,"AA5522",Color::ManualSource::Web));
  assert(Color::noteManualColor(job,"112233",Color::ManualSource::Lcd));
  assert(!Color::noteManualColor(job+1,"FFFFFF",Color::ManualSource::Web));
  assert(!Color::noteManualColor(job,"XXXXXX",Color::ManualSource::Web));
  assert(!std::strcmp(Color::lastMeasurement().manualWebHex,"AA5522"));
  assert(!std::strcmp(Color::lastMeasurement().manualLcdHex,"112233"));
  assert(!Color::setColorProfile(Optical::ColorProfile{},1));
  assert(!Color::setCorrection({101,0,true}));
  assert(Color::setCorrection({220,-30,false})); Color::tick();
  assert(Color::calibrated() && stored==encoded && writes==1 && Color::result().id==job);
  assert(!std::strcmp(Color::result().hex,Color::result().originalHex));
  assert(!std::strcmp(Color::lastMeasurement().result.hex,snapshot.result.hex));
  assert(Color::lastMeasurement().correction.base.enabled);
  assert(Color::correctionRevision()==1 && storedProfile.size()==20 && storedCorrection==0);
  const auto saved=storedProfile;
  failCorrection = true;
  assert(Color::setCorrection({})); Color::tick();
  assert(Color::correctionRevision()==2 && !Color::correction().enabled);
  assert(storedProfile==saved && stored==encoded);
  const auto interrupted=Color::beginCalibration();
  assert(interrupted && Color::capture(interrupted));
  Color::tick();
  Color::cancelCalibration(interrupted);
  Color::tick();
  assert(!device.busy && Color::calibrationStage(interrupted)<0 && stored==encoded);
  failCorrection = false;
  assert(Color::setCorrection({})); Color::tick();
  assert(Color::correction().enabled && Color::correction().saturation==200 && Color::correction().hue==-30);
  auto detail=Color::colorProfile();
  detail.detail.enabled=true;
  const auto before=storedProfile;
  assert(storedProfile==before && !Color::colorProfile().detail.enabled);
  assert(Color::setColorProfile(detail)); Color::tick();
  assert(Color::colorProfile().detail.enabled && storedProfile!=before && stored==encoded);
  device.present = false; Color::tick();
  assert(!Color::measure() && !Color::result().hex[0]);
  device.present = true;
  const auto cancelled=Color::measure();
  Color::tick();
  assert(cancelled && device.busy && !Color::cancelMeasurement(cancelled+1));
  assert(Color::cancelMeasurement(cancelled));
  Color::tick();
  assert(!Color::busy() && !device.busy && !Color::result().hex[0]);
  assert(Color::measure()); Color::tick();
  device.busy = device.valid = device.present = false; Color::tick();
  assert(!Color::busy() && !Color::result().hex[0]);
  device.present = true;
  assert(Color::measure()); Color::tick();
  device.busy = false; device.valid = true; device.saturated = 1; Color::tick();
  assert(!Color::busy() && !Color::result().hex[0]);
  assert(Color::configure({6,35,8})); Color::tick();
  assert(!Color::calibrated() && writes==2 && Color::profile().ms==35);
  assert(Color::configure({},true)); Color::tick();
  assert(!Color::calibrated() && writes==3 && Color::profile()==Optical::Profile{});
  assert(starts>20);
}
