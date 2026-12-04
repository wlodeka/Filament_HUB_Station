#include "config_backup.h"

#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <nvs.h>
#include <cstring>
#include <memory>

#include "app_config.h"
#include "optical_model.h"
#include "hsv_correction.h"
#include "prefs_store.h"
#include "u1_service.h"

namespace ConfigBackup {
namespace {
constexpr const char* project = "FHS PRO";
constexpr const char* hardware = "GUITION-JC3248W535";
constexpr const char* journal = "fhs_restore";
enum class Kind { Bool, Byte, Int, UInt, Float, Text, Endpoint, U1Origin, Optical, Hsv, TagFormat };
struct Entry {
  const char* group;
  const char* key;
  Kind kind;
  double lower = 0, upper = 0;
};
using K = Kind;
#define DRY(material) \
  {"drying","dry_y_" #material,K::Int,0,3650}, \
  {"drying","dry_r_" #material,K::Int,0,3650}, \
  {"drying","dry_s_" #material,K::Bool}
constexpr Entry entries[] = {
  {"device","mdns_host",K::Text,0,63}, {"device","net_domain",K::Text,0,63},
  {"device","mdns_on",K::Bool}, {"device","tz",K::Text,0,96},
  {"device","list_limit",K::Byte,5,100}, {"device","loc_limit",K::Byte,5,100},
  {"device","ip_bar_mode",K::Byte,0,4}, {"device","log_dest",K::Byte,0,2},
  {"device","log_lvl",K::Byte,0,2}, {"device","sd_log",K::Bool},
  {"scale","cal_factor",K::Float,-10000000,10000000},
  {"scale","zero_offset",K::Int,-8388608,8388607},
  {"scale","scale_fitted",K::Bool}, {"scale","bag_weight",K::Float,0,10000},
  {"scale","whole_gram",K::Bool}, {"scale","auto_tare",K::Bool},
  {"optical","optical_v1",K::Optical}, {"optical","optical_c4",K::Hsv},
  {"optical","optical_hsv",K::UInt,0,UINT32_MAX},
  {"nfc","tagwr_mode",K::Byte,0,2}, {"nfc","tagwrite_ask",K::Bool},
  {"nfc","tagwrite_fmt",K::TagFormat}, {"nfc","tagmism_ask",K::Bool},
  {"nfc","snapmaker",K::Bool}, {"nfc","tag_field",K::Byte,0,255},
  {"nfc","cu_write",K::Bool}, {"nfc","tag2_ask",K::Bool}, {"nfc","unk_ask",K::Bool},
  {"managers","backend_mode",K::Byte,0,2}, {"managers","spoolman_ip",K::Endpoint},
  {"managers","filaman_host",K::Endpoint}, {"managers","bb_host",K::Endpoint},
  {"managers","tls_keep",K::Byte,0,255}, {"managers","flm_btags",K::Bool},
  {"managers","flm_extid",K::Bool},
  {"u1","u1_config",K::U1Origin},
  {"drying","dry_mode",K::Byte,0,2}, {"drying","dry_man_y",K::Int,0,3650},
  {"drying","dry_man_r",K::Int,0,3650}, {"drying","dry_mult_s",K::Float,1,10},
  DRY(PLA), DRY(PETG), DRY(ABS), DRY(ASA), DRY(TPU), DRY(PA), DRY(PC),
  {"interface","bright",K::Byte,BRIGHT_MIN,BRIGHT_MAX}, {"interface","ui_gain",K::UInt,100,300},
  {"interface","dim_min",K::UInt,0,1440}, {"interface","off_min",K::UInt,0,1440},
  {"interface","sleep_min",K::UInt,0,1440}, {"interface","wake_load",K::Bool},
  {"interface","audio_cfg",K::UInt,0,UINT32_MAX},
  {"interface","lang",K::Byte,0,3}, {"interface","date_fmt",K::Byte,0,2}
};
#undef DRY

class Storage {
public:
  nvs_handle_t handle{};
  esp_err_t open(const char* name, nvs_open_mode_t mode) { return nvs_open(name,mode,&handle); }
  ~Storage() { if (handle) nvs_close(handle); }
};

bool textKind(Kind kind) {
  return kind == K::Text || kind == K::Endpoint || kind == K::U1Origin ||
         kind == K::Optical || kind == K::Hsv;
}

bool hexNumber(const char* start, unsigned count, uint64_t& value) {
  value=0;
  for (unsigned i=0;i<count;++i) {
    const char c=start[i];
    if (c>='0' && c<='9') value=value*16+c-'0';
    else if (c>='A' && c<='F') value=value*16+c-'A'+10;
    else return false;
  }
  return true;
}

bool endpoint(const char* text) {
  if (!*text) return true;
  if (!strncmp(text,"https://",8)) text+=8;
  else if (!strncmp(text,"http://",7)) text+=7;
  // Only hosts and ports. User-info and URL query secrets are never exported.
  char origin[U1::originSize];
  if (snprintf(origin,sizeof origin,"http://%s",text) >= int(sizeof origin)) return false;
  char normalized[U1::originSize];
  return U1::normalizeOrigin(origin,normalized);
}

bool integer(JsonVariantConst value,int minimum,int maximum) {
  return value.is<int>() && value.as<int>()>=minimum && value.as<int>()<=maximum;
}

bool readOptical(JsonVariantConst value,Optical::Calibration& calibration) {
  const auto object=value.as<JsonObjectConst>();
  const auto profile=object["profile"].as<JsonObjectConst>();
  if (object.size()!=5 || !object["valid"].is<bool>() || profile.size()!=3 ||
      !integer(profile["gain"],0,10) || !integer(profile["ms"],5,100) ||
      !integer(profile["current"],4,10)) return false;
  calibration.valid=object["valid"].as<bool>();
  calibration.profile={profile["gain"].as<uint8_t>(),profile["ms"].as<uint8_t>(),
                       profile["current"].as<uint8_t>()};
  const char* names[]={"empty","white","black"};
  for (int i=0;i<3;++i) {
    const auto channels=object[names[i]].as<JsonArrayConst>();
    if (channels.size()!=10) return false;
    for (unsigned j=0;j<10;++j) {
      if (!integer(channels[j],0,65535)) return false;
      calibration.reference[i][j]=channels[j].as<uint16_t>();
    }
  }
  return Optical::profileValid(calibration.profile) &&
         (!calibration.valid || Optical::referenceValid(calibration,2));
}

bool readHsv(JsonVariantConst value,Optical::ColorProfile& profile) {
  const auto root=value.as<JsonObjectConst>();
  const auto base=root["base"].as<JsonObjectConst>();
  const auto detail=root["detail"].as<JsonObjectConst>();
  if (root.size()!=2 || base.size()!=4 || detail.size()!=7 || !base["enabled"].is<bool>() ||
      !detail["enabled"].is<bool>()) return false;
  for (const char* name:{"saturation","hue","brightness"})
    if (!integer(base[name],-30,220)) return false;
  for (const char* name:{"saturation","red","orange","yellow","blue","green"})
    if (!integer(detail[name],-15,200)) return false;
  profile.base={base["saturation"].as<int>(),base["hue"].as<int>(),
                base["enabled"].as<bool>(),base["brightness"].as<int>()};
  profile.detail={detail["saturation"].as<int>(),detail["red"].as<int>(),detail["orange"].as<int>(),
    detail["yellow"].as<int>(),detail["blue"].as<int>(),detail["green"].as<int>(),detail["enabled"].as<bool>()};
  return Optical::correctionValid(profile.base) && Optical::detailValid(profile.detail);
}

bool valid(const Entry& entry, JsonVariantConst value) {
  if (value.isNull()) return true; // An explicitly absent key uses the firmware default.
  if (entry.kind==K::Optical) {
    Optical::Calibration calibration;
    return readOptical(value,calibration);
  }
  if (entry.kind==K::Hsv) {
    Optical::ColorProfile profile;
    return readHsv(value,profile);
  }
  if (textKind(entry.kind)) {
    if (!value.is<const char*>()) return false;
    const auto text=value.as<JsonString>();
    const char* chars=text.c_str();
    const size_t size=text.size();
    if (strlen(chars)!=size || size>Optical::encodedSize-1) return false;
    switch (entry.kind) {
      case K::Endpoint: return endpoint(chars);
      case K::U1Origin: {
        char origin[U1::originSize];
        return size>=2 && chars[1]=='|' &&
          ((chars[0]=='0' && size==2) ||
           ((chars[0]=='0' || chars[0]=='1') && U1::normalizeOrigin(chars+2,origin)));
      }
      case K::Text:
        if (size>entry.upper) return false;
        for (size_t i=0;i<size;++i)
          if (static_cast<unsigned char>(chars[i])<32 || chars[i]==127) return false;
        return true;
      default: return false;
    }
  }
  if (entry.kind==K::Bool) return value.is<bool>();
  if (entry.kind==K::TagFormat)
    return value.is<uint8_t>() && (value.as<int>()==0 || value.as<int>()==1 || value.as<int>()==3);
  if (entry.kind==K::Float ? !value.is<double>() :
      entry.kind==K::Int ? !value.is<int32_t>() : !value.is<uint32_t>()) return false;
  const double n=value.as<double>();
  return std::isfinite(n) && n>=entry.lower && n<=entry.upper &&
         (strcmp(entry.key,"cal_factor") || std::abs(n)>=CAL_FACTOR_BROKEN) &&
         (strcmp(entry.key,"tag_field") || n<=3 || n==255);
}

bool readValue(nvs_handle_t handle, const Entry& entry, JsonVariant target) {
  esp_err_t err;
  if (!handle) return target.set(nullptr);
  if (textKind(entry.kind)) {
    char text[Optical::encodedSize];
    size_t size=sizeof text;
    err=nvs_get_str(handle,entry.key,text,&size);
    if (err==ESP_OK) return target.set(JsonString(text));
  } else if (entry.kind==K::Float) {
    float v;
    size_t size=sizeof v;
    err=nvs_get_blob(handle,entry.key,&v,&size);
    if (err==ESP_OK) return size==sizeof v && std::isfinite(v) && target.set(v);
  } else if (entry.kind==K::Int) {
    int32_t v;
    err=nvs_get_i32(handle,entry.key,&v);
    if (err==ESP_OK) return target.set(v);
  } else if (entry.kind==K::UInt) {
    uint32_t v;
    err=nvs_get_u32(handle,entry.key,&v);
    if (err==ESP_OK) return target.set(v);
  } else {
    uint8_t v;
    err=nvs_get_u8(handle,entry.key,&v);
    if (err==ESP_OK) return entry.kind==K::Bool ? v<=1 && target.set(v!=0) : target.set(v);
  }
  return err==ESP_ERR_NVS_NOT_FOUND && target.set(nullptr);
}

bool writeValue(nvs_handle_t handle, const Entry& entry, JsonVariantConst value) {
  if (value.isNull()) {
    const auto err=nvs_erase_key(handle,entry.key);
    return err==ESP_OK || err==ESP_ERR_NVS_NOT_FOUND;
  }
  if (textKind(entry.kind)) return nvs_set_str(handle,entry.key,value.as<const char*>())==ESP_OK;
  switch (entry.kind) {
    case K::Bool: return nvs_set_u8(handle,entry.key,value.as<bool>() ? 1 : 0)==ESP_OK;
    case K::Float: {
      const auto v=value.as<float>();
      return nvs_set_blob(handle,entry.key,&v,sizeof v)==ESP_OK;
    }
    case K::Int: return nvs_set_i32(handle,entry.key,value.as<int32_t>())==ESP_OK;
    case K::UInt: return nvs_set_u32(handle,entry.key,value.as<uint32_t>())==ESP_OK;
    default: return nvs_set_u8(handle,entry.key,value.as<uint8_t>())==ESP_OK;
  }
}

bool writeSelected(nvs_handle_t handle,const Entry& entry,JsonVariantConst value) {
  if (value.isNull()) return writeValue(handle,entry,value);
  if (entry.kind==K::Optical) {
    Optical::Calibration calibration;
    if (!readOptical(value,calibration)) return false;
    char text[Optical::encodedSize];
    Optical::encode(calibration,text);
    return nvs_set_str(handle,entry.key,text)==ESP_OK;
  }
  if (entry.kind==K::Hsv) {
    Optical::ColorProfile profile;
    if (!readHsv(value,profile)) return false;
    char text[21];
    snprintf(text,sizeof text,"4:%08X:%09llX",unsigned(Optical::packCorrection(profile.base)),
             static_cast<unsigned long long>(Optical::packDetail(profile.detail)));
    return nvs_set_str(handle,entry.key,text)==ESP_OK;
  }
  return writeValue(handle,entry,value);
}

bool unpackOptics(JsonObject group) {
  if (const char* raw=group["optical_v1"].as<const char*>()) {
    Optical::Calibration calibration;
    if (!Optical::decode(raw,strlen(raw),calibration)) return false;
    auto value=group["optical_v1"].to<JsonObject>();
    value["valid"]=calibration.valid;
    value["profile"]["gain"]=calibration.profile.gain;
    value["profile"]["ms"]=calibration.profile.ms;
    value["profile"]["current"]=calibration.profile.current;
    const char* names[]={"empty","white","black"};
    for (int i=0;i<3;++i) {
      auto array=value[names[i]].to<JsonArray>();
      for (auto channel:calibration.reference[i]) array.add(channel);
    }
  }
  if (const char* raw=group["optical_c4"].as<const char*>()) {
    uint64_t baseBits=0, detailBits=0;
    if (strlen(raw)!=20 || raw[0]!='4' || raw[1]!=':' || raw[10]!=':' ||
        !hexNumber(raw+2,8,baseBits) || !hexNumber(raw+11,9,detailBits)) return false;
    const auto base=Optical::unpackCorrection(uint32_t(baseBits));
    const auto detail=Optical::unpackDetail(detailBits);
    if (Optical::packCorrection(base)!=baseBits || Optical::packDetail(detail)!=detailBits) return false;
    auto value=group["optical_c4"].to<JsonObject>();
    auto baseJson=value["base"].to<JsonObject>();
    baseJson["saturation"]=base.saturation;
    baseJson["hue"]=base.hue;
    baseJson["brightness"]=base.brightness;
    baseJson["enabled"]=base.enabled;
    auto detailJson=value["detail"].to<JsonObject>();
    detailJson["saturation"]=detail.saturation;
    detailJson["red"]=detail.red;
    detailJson["orange"]=detail.orange;
    detailJson["yellow"]=detail.yellow;
    detailJson["blue"]=detail.blue;
    detailJson["green"]=detail.green;
    detailJson["enabled"]=detail.enabled;
  }
  return true;
}

void envelope(JsonDocument& doc) {
  doc["project"]=project;
  doc["format"]=1;
  doc["firmware"]=FW_VERSION;
  doc["hardware"]=hardware;
}

bool snapshot(JsonDocument& out, JsonObjectConst selection, const char* assignKey = nullptr) {
  Storage conf;
  const auto err=conf.open(PREFS_NAMESPACE,NVS_READONLY);
  if (err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) return false;
  envelope(out);
  for (const auto& entry:entries) {
    if (!selection.isNull() && selection[entry.group].isNull()) continue;
    auto group=out["sections"][entry.group].as<JsonObject>();
    if (group.isNull()) group=out["sections"][entry.group].to<JsonObject>();
    group[entry.key]=nullptr;
    if (!readValue(conf.handle,entry,group[entry.key])) return false;
  }
  if (assignKey && selection["u1"].is<JsonObjectConst>()) {
    const Entry assign={"u1",assignKey,K::Text};
    out["previousAssign"]=nullptr;
    if (!readValue(conf.handle,assign,out["previousAssign"])) return false;
  }
  return !out.overflowed();
}

bool saveDoc(nvs_handle_t handle, const char* key, const JsonDocument& doc) {
  const auto length=measureJson(doc);
  if (!length || length>maxJson) return false;
  std::unique_ptr<char[]> text(new(std::nothrow) char[length]);
  if (!text || serializeJson(doc,text.get(),length)!=length) return false;
  return nvs_set_blob(handle,key,text.get(),length)==ESP_OK && nvs_commit(handle)==ESP_OK;
}

bool readDoc(nvs_handle_t handle, const char* key, size_t length, JsonDocument& doc) {
  if (!length || length>maxJson) return false;
  std::unique_ptr<char[]> text(new(std::nothrow) char[length]);
  if (!text) return false;
  return nvs_get_blob(handle,key,text.get(),&length)==ESP_OK &&
    !deserializeJson(doc,static_cast<const char*>(text.get()),length,DeserializationOption::NestingLimit(5));
}

bool setOutcome(nvs_handle_t handle, Outcome result) {
  return nvs_set_u8(handle,"result",uint8_t(result))==ESP_OK && nvs_commit(handle)==ESP_OK;
}

Outcome getOutcome(nvs_handle_t handle) {
  uint8_t result=0;
  if (nvs_get_u8(handle,"result",&result)!=ESP_OK || result>uint8_t(Outcome::Reverted)) return Outcome::None;
  return Outcome(result);
}

bool remove(nvs_handle_t handle, const char* key) {
  const auto err=nvs_erase_key(handle,key);
  return (err==ESP_OK || err==ESP_ERR_NVS_NOT_FOUND) && nvs_commit(handle)==ESP_OK;
}

bool apply(const JsonDocument& doc, bool undo) {
  Storage conf;
  if (conf.open(PREFS_NAMESPACE,NVS_READWRITE)!=ESP_OK) return false;
  const auto groups=doc["sections"].as<JsonObjectConst>();
  const bool restoreU1=!groups["u1"].isNull();
  if (restoreU1 && !undo) {
    char origin[U1::originSize+2];
    size_t size=sizeof origin;
    const auto previous=nvs_get_str(conf.handle,"u1_config",origin,&size);
    const auto wanted=groups["u1"]["u1_config"];
    const bool unchanged=wanted.isNull() ? previous==ESP_ERR_NVS_NOT_FOUND :
      previous==ESP_OK && !strcmp(origin,wanted.as<const char*>());
    // Permission to assign to one printer must not follow a changed origin.
    if (!unchanged && nvs_set_str(conf.handle,"u1_assign","-")!=ESP_OK) return false;
  }
  for (const auto& entry:entries) {
    const auto group=groups[entry.group].as<JsonObjectConst>();
    if (!group.isNull() && !(undo ? writeValue(conf.handle,entry,group[entry.key]) :
        writeSelected(conf.handle,entry,group[entry.key]))) return false;
  }
  if (restoreU1 && undo) {
    const Entry assign={"u1","u1_assign",K::Text};
    if (!writeValue(conf.handle,assign,doc["previousAssign"])) return false;
  }
  return nvs_commit(conf.handle)==ESP_OK;
}
}

bool exportTo(JsonDocument& doc) {
  return snapshot(doc,{}) && unpackOptics(doc["sections"]["optical"].as<JsonObject>()) && validate(doc);
}

bool parse(JsonDocument& doc,const char* text,size_t length) {
  if (!text || !length || length>maxJson || memchr(text,0,length)) return false;
  struct Reader {
    const char* next;
    const char* end;
    int read() { return next==end ? -1 : static_cast<unsigned char>(*next++); }
    size_t readBytes(char* out,size_t count) {
      count=std::min(count,size_t(end-next));
      memcpy(out,next,count);
      next+=count;
      return count;
    }
  } reader{text,text+length};
  if (deserializeJson(doc,reader,DeserializationOption::NestingLimit(5))) return false;
  for (int c=reader.read();c>=0;c=reader.read())
    if (c!=' ' && c!='\n' && c!='\r' && c!='\t') return false;
  return validate(doc);
}

bool validate(JsonDocument& doc) {
  if (!doc.is<JsonObject>() || doc.size()!=5 || !doc["project"].is<const char*>() ||
      doc["project"]!=project || !doc["format"].is<unsigned>() || doc["format"]!=1 ||
      !doc["firmware"].is<const char*>() || doc["firmware"]!=FW_VERSION ||
      !doc["hardware"].is<const char*>() || doc["hardware"]!=hardware) return false;
  auto groups=doc["sections"].as<JsonObject>();
  if (groups.isNull() || groups.size()==0) return false;
  for (JsonPair group:groups) {
    const auto values=group.value().as<JsonObjectConst>();
    size_t expected=0;
    for (const auto& entry:entries) {
      if (strcmp(entry.group,group.key().c_str())) continue;
      ++expected;
      if (values[entry.key].isUnbound() || !valid(entry,values[entry.key])) return false;
    }
    if (!expected || expected!=values.size()) return false;
  }
  return !doc.overflowed();
}

bool destinationsSafe(const JsonDocument& selected) {
  const auto managers=selected["sections"]["managers"].as<JsonObjectConst>();
  if (managers.isNull()) return true;
  Storage conf;
  const auto opened=conf.open(PREFS_NAMESPACE,NVS_READONLY);
  if (opened==ESP_ERR_NVS_NOT_FOUND) return true;
  if (opened!=ESP_OK) return false;
  const struct { const char* endpoint; const char* credential; } bindings[]={
    {"spoolman_ip","sm_secret"}, {"bb_host","bb_key"}, {"filaman_host","filaman_key"},
    {"filaman_host","filaman_dev"}
  };
  for (const auto& binding:bindings) {
    size_t size=0;
    const auto credential=nvs_get_str(conf.handle,binding.credential,nullptr,&size);
    if (credential==ESP_ERR_NVS_NOT_FOUND || (credential==ESP_OK && size<=1)) continue;
    if (credential!=ESP_OK) return false;
    char host[Optical::encodedSize];
    size=sizeof host;
    const auto saved=nvs_get_str(conf.handle,binding.endpoint,host,&size);
    const auto wanted=managers[binding.endpoint];
    if (wanted.isNull() ? saved!=ESP_ERR_NVS_NOT_FOUND :
        saved!=ESP_OK || strcmp(host,wanted.as<const char*>())) return false;
  }
  return true;
}

bool stage(const JsonDocument& selected) {
  if (!destinationsSafe(selected)) return false;
  Storage log;
  if (log.open(journal,NVS_READWRITE)!=ESP_OK) return false;
  size_t size;
  if (nvs_get_blob(log.handle,"plan",nullptr,&size)!=ESP_ERR_NVS_NOT_FOUND ||
      nvs_get_blob(log.handle,"undo",nullptr,&size)!=ESP_ERR_NVS_NOT_FOUND) return false;
  return setOutcome(log.handle,Outcome::Pending) && saveDoc(log.handle,"plan",selected);
}

bool recoverAtBoot() {
  Storage check;
  const auto present=check.open(journal,NVS_READONLY);
  if (present==ESP_ERR_NVS_NOT_FOUND) return true;
  if (present!=ESP_OK) return false;
  Storage log;
  const auto opened=log.open(journal,NVS_READWRITE);
  if (opened!=ESP_OK) return false;
  size_t size=0;
  const auto plan=nvs_get_blob(log.handle,"plan",nullptr,&size);
  const auto state=getOutcome(log.handle);
  if (plan==ESP_ERR_NVS_NOT_FOUND) {
    return remove(log.handle,"undo") &&
      (state!=Outcome::Pending || setOutcome(log.handle,Outcome::Reverted));
  }
  if (plan!=ESP_OK) return false;
  if (state==Outcome::Restored || state==Outcome::Reverted)
    return remove(log.handle,"plan") && remove(log.handle,"undo");
  if (state!=Outcome::Pending) return false;
  size_t undoSize=0;
  const auto undoState=nvs_get_blob(log.handle,"undo",nullptr,&undoSize);
  if (undoState!=ESP_OK && undoState!=ESP_ERR_NVS_NOT_FOUND) return false;
  JsonDocument wanted, previous;
  if (undoState==ESP_OK) {
    // The durable undo record predates every ordinary NVS write. Recovery is
    // safe to retry after another reboot until the outcome has been committed.
    if (!readDoc(log.handle,"undo",undoSize,previous) || !apply(previous,true)) return false;
  } else {
    if (readDoc(log.handle,"plan",size,wanted) && validate(wanted) && destinationsSafe(wanted) &&
        snapshot(previous,wanted["sections"].as<JsonObjectConst>(),"u1_assign") &&
        saveDoc(log.handle,"undo",previous)) {
      if (apply(wanted,false) && setOutcome(log.handle,Outcome::Restored))
        return remove(log.handle,"plan") && remove(log.handle,"undo");
      if (!apply(previous,true)) return false;
    }
  }
  return setOutcome(log.handle,Outcome::Reverted) &&
         remove(log.handle,"plan") && remove(log.handle,"undo");
}

Outcome outcome() {
  Storage log;
  return log.open(journal,NVS_READONLY)==ESP_OK ? getOutcome(log.handle) : Outcome::None;
}
}
#endif
