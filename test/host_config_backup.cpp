// Compile with src/services/config_backup.cpp, ArduinoJson and -Itest/backup_stubs.
// The fake persists each successful mutation across simulated restarts,
// including mutations performed before nvs_commit(), as ESP-IDF NVS may.
#include "nvs.h"
#include "services/config_backup.h"
#include "services/hsv_correction.h"
#include "services/optical_model.h"
#include "services/u1_service.h"
#include "app_config.h"

#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {
struct Restart {};
struct Item {
  char type;
  std::vector<uint8_t> bytes;
};
using Table=std::map<std::string,Item>;
Table settings, journal;
int injectAt=-1, step=0;
bool failByRestart=false;
constexpr esp_err_t failure=2;
Table& table(nvs_handle_t h) {return h==1 ? settings : journal;}
bool interrupted() {
  if (step++!=injectAt) return false;
  if (failByRestart) throw Restart{};
  return true;
}
esp_err_t put(nvs_handle_t h,const char* key,const void* bytes,size_t length,char type) {
  if (interrupted()) return failure;
  const auto* start=static_cast<const uint8_t*>(bytes);
  table(h)[key]={type,{start,start+length}};
  return ESP_OK;
}
esp_err_t get(nvs_handle_t h,const char* key,void* out,size_t* length,char type) {
  const auto& t=table(h);
  const auto entry=t.find(key);
  if (entry==t.end()) return ESP_ERR_NVS_NOT_FOUND;
  const auto& item=entry->second;
  if (type!=item.type || (out && *length<item.bytes.size())) return failure;
  *length=item.bytes.size();
  if (out) memcpy(out,item.bytes.data(),*length);
  return ESP_OK;
}
}

esp_err_t nvs_open(const char* ns,nvs_open_mode_t mode,nvs_handle_t* result) {
  const nvs_handle_t h=!strcmp(ns,"spoolscale_g") ? 1 : 2;
  if (mode==NVS_READONLY && table(h).empty()) return ESP_ERR_NVS_NOT_FOUND;
  *result=h;
  return ESP_OK;
}
void nvs_close(nvs_handle_t) {}
esp_err_t nvs_commit(nvs_handle_t) {return ESP_OK;}
esp_err_t nvs_erase_key(nvs_handle_t h,const char* key) {
  if (!table(h).count(key)) return ESP_ERR_NVS_NOT_FOUND;
  if (interrupted()) return failure;
  table(h).erase(key);
  return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h,const char* k,const void* x,size_t n) {return put(h,k,x,n,'b');}
esp_err_t nvs_get_blob(nvs_handle_t h,const char* k,void* x,size_t* n) {return get(h,k,x,n,'b');}
esp_err_t nvs_set_str(nvs_handle_t h,const char* k,const char* x) {return put(h,k,x,strlen(x)+1,'s');}
esp_err_t nvs_get_str(nvs_handle_t h,const char* k,char* x,size_t* n) {return get(h,k,x,n,'s');}
#define FAKE_NVS(type,T,letter) \
  esp_err_t nvs_set_##type(nvs_handle_t h,const char* k,T x) {return put(h,k,&x,sizeof x,letter);} \
  esp_err_t nvs_get_##type(nvs_handle_t h,const char* k,T* x) {size_t n=sizeof *x;return get(h,k,x,&n,letter);}
FAKE_NVS(u8,uint8_t,'1')
FAKE_NVS(i32,int32_t,'i')
FAKE_NVS(u32,uint32_t,'u')
#undef FAKE_NVS

// Host seam for the printer URL function. The firmware calls its real implementation.
bool U1::normalizeOrigin(const char* s,char (&out)[originSize]) {
  if (strncmp(s,"http://",7) || strlen(s)<=7 || strlen(s)>=sizeof out ||
      strpbrk(s+7,"@?# ")) return false;
  snprintf(out,sizeof out,"%s",s);
  return true;
}

namespace {
JsonDocument snapshot() {
  JsonDocument doc;
  assert(ConfigBackup::exportTo(doc));
  return doc;
}
void putExample() {
  assert(nvs_set_u8(1,"bright",185)==ESP_OK);
  assert(nvs_set_u8(1,"mdns_on",1)==ESP_OK);
  assert(nvs_set_u8(1,"lang",3)==ESP_OK);
  assert(nvs_set_u32(1,"ui_gain",260)==ESP_OK);
  assert(nvs_set_i32(1,"zero_offset",53445)==ESP_OK);
  assert(nvs_set_i32(1,"dry_y_PLA",30)==ESP_OK);
  float calibration=123.25f;
  assert(nvs_set_blob(1,"cal_factor",&calibration,sizeof calibration)==ESP_OK);
  Optical::Calibration optics;
  for (auto& sample:optics.reference[0]) sample=100;
  for (auto& sample:optics.reference[1]) sample=1000;
  for (auto& sample:optics.reference[2]) sample=150;
  optics.valid=true;
  assert(Optical::referenceValid(optics,2));
  char encoded[Optical::encodedSize];
  Optical::encode(optics,encoded);
  assert(nvs_set_str(1,"optical_v1",encoded)==ESP_OK);
  assert(nvs_set_str(1,"wifi_pass","fixture-only")==ESP_OK);
  assert(nvs_set_str(1,"u1_config","1|http://printer.local")==ESP_OK);
  assert(nvs_set_str(1,"u1_assign","http://printer.local")==ESP_OK);
}
bool same(JsonDocument a,JsonDocument b) {
  std::string first, second;
  serializeJson(a,first); serializeJson(b,second);
  return first==second;
}
}

int main() {
  assert(ConfigBackup::recoverAtBoot());
  putExample();
  // Use the firmware's actual default packing to seed both profiles.
  Optical::ColorProfile hsv;
  hsv.base.enabled=true;
  hsv.detail.enabled=true;
  char c4[21];
  snprintf(c4,sizeof c4,"4:%08X:%09llX",unsigned(Optical::packCorrection(hsv.base)),
    static_cast<unsigned long long>(Optical::packDetail(hsv.detail)));
  assert(nvs_set_str(1,"optical_c4",c4)==ESP_OK);
  const auto original=snapshot();
  std::string json;
  serializeJsonPretty(original,json);
  assert(json.find("fixture-only")==std::string::npos && json.find("wifi_pass")==std::string::npos);
  assert(json.find("u1_assign")==std::string::npos && json.size()<ConfigBackup::maxJson);
  JsonDocument imported;
  assert(ConfigBackup::parse(imported,json.c_str(),json.size()));
  JsonDocument trailing;
  const std::string junk=json+"{}";
  assert(!ConfigBackup::parse(trailing,junk.c_str(),junk.size()));
  for (const char* invalid:{"[]","{","{ \"sections\": {} }"}) {
    JsonDocument doc;
    assert(deserializeJson(doc,invalid) || !ConfigBackup::validate(doc));
  }
  auto wrong=imported;
  wrong["hardware"]="WT32";
  assert(!ConfigBackup::validate(wrong));
  wrong=imported; wrong["firmware"]="v1.1.0-beta.7";
  assert(!ConfigBackup::validate(wrong));
  wrong=imported; wrong["sections"]["device"]["wifi_pass"]="do not write";
  assert(!ConfigBackup::validate(wrong));
  wrong=imported; wrong["sections"]["device"].remove("mdns_on");
  assert(!ConfigBackup::validate(wrong));
  wrong=imported; wrong["sections"]["optical"]["optical_v1"]="not calibration";
  assert(!ConfigBackup::validate(wrong));
  wrong=imported; wrong["sections"]["interface"]["bright"]=0;
  assert(!ConfigBackup::validate(wrong));
  wrong=imported; wrong["sections"]["device"]["mdns_on"]=1;
  assert(!ConfigBackup::validate(wrong));
  assert(nvs_set_str(1,"bb_key","fixture-key")==ESP_OK);
  wrong=imported; wrong["sections"]["managers"]["bb_host"]="example.local";
  assert(ConfigBackup::validate(wrong) && !ConfigBackup::stage(wrong));

  assert(nvs_set_u8(1,"bright",105)==ESP_OK);
  assert(nvs_set_i32(1,"zero_offset",-450)==ESP_OK);
  assert(nvs_set_str(1,"u1_config","1|http://other-printer.local")==ESP_OK);
  assert(nvs_set_str(1,"u1_assign","http://other-printer.local")==ESP_OK);
  const Table modified=settings;
  const auto before=snapshot();
  auto collect=[&](int at,bool power) {
    settings=modified;
    journal.clear();
    assert(ConfigBackup::stage(imported));
    step=0;
    injectAt=at;
    failByRestart=power;
    try {ConfigBackup::recoverAtBoot();} catch (const Restart&) {}
    injectAt=-1;
    assert(ConfigBackup::recoverAtBoot());
    const auto after=snapshot();
    const bool restored=ConfigBackup::outcome()==ConfigBackup::Outcome::Restored;
    assert(same(after,restored ? original : before));
    assert(settings.at("wifi_pass").bytes==modified.at("wifi_pass").bytes);
    assert(restored ? settings.at("u1_assign").bytes[0]=='-' :
      settings.at("u1_assign").bytes==modified.at("u1_assign").bytes);
  };
  collect(-1,false);
  for (int i=0;i<80;++i) {
    collect(i,true);
    collect(i,false);
  }
  settings=modified;
  journal.clear();
  auto calibrations=imported;
  for (const char* section:{"device","nfc","managers","u1","drying","interface"})
    calibrations["sections"].remove(section);
  assert(ConfigBackup::validate(calibrations));
  assert(ConfigBackup::stage(calibrations) && ConfigBackup::recoverAtBoot());
  const auto partial=snapshot();
  assert(partial["sections"]["scale"]==original["sections"]["scale"]);
  assert(partial["sections"]["optical"]==original["sections"]["optical"]);
  assert(partial["sections"]["interface"]==before["sections"]["interface"]);
  puts("PASS: round-trip, selected calibrations, credentials, malformed data, 160 interrupted/write-failure schedules");
}
