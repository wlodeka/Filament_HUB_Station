// Links the actual edition_spools.cpp and tag_uid.cpp. Only the Arduino
// clock, backend worker transport, sensor and Spoolman server are simulated.
#include <cassert>
#include "services/edition_spools.h"
#include "app/app_state.h"
#include "app/backend_switch.h"
#include "hardware/as7341.h"
#include "services/backend_job.h"
#include "services/optical_color.h"
#include "services/spoolman_api.h"
#include "ui/spoolman_lookup.h"
#include "web/web_access.h"

bool wifi_ok=true, sm_reachable=true, sm_found=true, sm_archived=false;
int sm_id=16, sm_filament_id=6, sm_dup_count=1;
char sm_tag_values[TAG_FIELD_COUNT][CARD_UIDS_MAX]{}, sm_hw_uid_value[CARD_UIDS_MAX]{};
char cfg_spoolman_base[80]="http://isolated.invalid";
BambuTagData g_tag{};
float scale_weight_g=0;

namespace {
uint32_t now=1000, backendRevision=1, accessRevision=0, randomValue=123;
bool tagPresent=true, available=true, service=true, archive=false, multiple=false, duplicate=false;
bool httpAvailable=true, verification=true, apply=true, extraLink=false, swapBeforeWrite=false;
int patchCode=200, filament=6;
unsigned patches=0;
const char* oldColor="AAAAAA";
Color::Result color;
Spectrum::Reading spectrum;
BackendRead runJob;
JsonDocument response;
BackendJobState state=BJS_IDLE;

JsonDocument complete(uint32_t id) {
  assert(id && state==BJS_RUNNING);
  BackendListResult ignored{};
  response.clear();
  runJob(response,ignored);
  state=BJS_DONE;
  editionSpoolTick();
  const char* text=editionSpoolResult(id);
  JsonDocument copy;
  assert(text && !deserializeJson(copy,text));
  return copy;
}
void spool(JsonObject target,int id,int definition,bool archived) {
  target["id"]=id; target["archived"]=archived;
  target["filament"]["name"]="Ocean";
  target["filament"]["material"]="PETG";
  target["filament"]["vendor"]["name"]="Vendor";
  target["filament"]["id"]=definition;
  target["filament"]["color_hex"]=oldColor;
  if (multiple) target["filament"]["multi_color_hexes"]="AAAAAA,BBBBBB";
  if (id==16 || (duplicate && id==17)) target["extra"]["card_uids"]="\"04A1B2C3, 10:11:12:13\"";
}
FilamentColorEdit::Target nfc() { return {editionColorContext(),0,color.id}; }
FilamentColorEdit::Target inventory() { return {{},16,color.id,FilamentColorEdit::Source::Web}; }
uint32_t review(const FilamentColorEdit::Target& target,const char* hex="abcdef") {
  const auto answer=complete(editionInspectColor(target,hex));
  assert((answer["ok"] | false) && (answer["spool"] | 0)==target.spool());
  assert(!strcmp(answer["next"] | "","ABCDEF"));
  assert((answer["count"] | 0)==2);
  return answer["token"] | 0u;
}
void noWrite(const FilamentColorEdit::Target& target,uint32_t token,const char* hex="ABCDEF") {
  const unsigned before=patches;
  const auto id=editionUpdateColor(target,token,hex);
  if (id) assert(!(complete(id)["ok"] | false));
  assert(patches==before);
}
}

unsigned long millis() { return now; }
uint32_t esp_random() { return ++randomValue; }
const char* backendBaseUrl() { return cfg_spoolman_base; }
bool backendIsConfigured() { return available; }
uint32_t backendGeneration() { return backendRevision; }
bool currentScaleTag() { return tagPresent; }
uint8_t tagFieldEffective() { return TAG_FIELD_CARD_UIDS; }
bool scaleHasCalibratedReading() { return false; }
bool scaleCanWriteSpool(int) { return false; }
bool lookupPending() { return false; }
bool lookupUnknownIsCertain() { return false; }
void lookupFollowUp(LookupOrigin,const char*) {}
void querySpoolman(const char*,LookupOrigin) {}
void spoolCacheForget(const char*) {}
bool otaWebUploadActive() { return false; }
bool webGateOpen(WebGate gate) { return gate==GATE_MAINT && service; }
uint32_t webMaintenanceRevision() { return accessRevision; }
namespace Color {
const Result& result() { return color; }
bool calibrated() { return true; }
uint32_t correctionRevision() { return 1; }
bool busy() { return false; }
}
namespace Spectrum { const Reading& reading() { return spectrum; } }
bool backendJobStartRead(const char* base,BackendRead callback) {
  assert(!strcmp(base,"http://isolated.invalid") && state==BJS_IDLE);
  runJob=callback; state=BJS_RUNNING; return true;
}
BackendJobState backendJobState() { return state; }
ArduinoJson::Allocator* backendJobJsonAllocator() { return ArduinoJson::detail::DefaultAllocator::instance(); }
JsonDocument& backendJobDoc() { return response; }
void backendJobTake() { state=BJS_IDLE; }
String spoolmanUrlEncode(const char* name) { return name; }
int spoolmanGetSpoolJson(const char*,int id,JsonDocument& doc,uint32_t,DeserializationError*) {
  if (!httpAvailable) return -1;
  if (id!=16 && id!=17) return 404;
  spool(doc.to<JsonObject>(),id,filament,archive);
  return 200;
}
int spoolmanGetJson(const char*,const char* path,JsonDocument& doc,uint32_t,JsonDocument*,DeserializationError*) {
  if (!httpAvailable) return -1;
  const std::string url=path;
  if (url=="/api/v1/filament/6") {
    if (!verification) return -1;
    doc["id"]=6; doc["color_hex"]=oldColor;
    return 200;
  }
  if (url.find("allow_archived=false")!=std::string::npos) {
    assert(url.find("limit=5")!=std::string::npos);
    auto rows=doc.to<JsonArray>();
    for (int i=0;i<5;i++) spool(rows.add<JsonObject>(),16+i,6,false);
    return 200;
  }
  assert(url.find("allow_archived=true")!=std::string::npos);
  const bool counting=url.find("filament.id=6")!=std::string::npos;
  auto rows=doc.to<JsonArray>();
  spool(rows.add<JsonObject>(),16,6,false);
  spool(rows.add<JsonObject>(),17,6,true);
  if (counting && extraLink) spool(rows.add<JsonObject>(),18,6,false);
  if (counting && swapBeforeWrite) {
    ++backendRevision;
    swapBeforeWrite=false;
  }
  return 200;
}
int spoolmanPatchFilamentColor(const char*,int id,const char* hex) {
  assert(id==6 && !strcmp(hex,"ABCDEF"));
  ++patches;
  if (apply && patchCode!=422) oldColor="ABCDEF";
  return patchCode;
}
int spoolmanPostJson(const char*,const char*,const String&,JsonDocument&,uint32_t) { assert(false); return -1; }
int spoolmanPatchExtraField(const char*,int,const char*,const char*,uint32_t) { assert(false); return -1; }
int spoolmanPatchSpoolRemaining(const char*,int,float,const char*,uint32_t) { assert(false); return -1; }

int main() {
  spectrum.present=true;
  color.id=1; std::strcpy(color.hex,"112233");
  std::strcpy(g_tag.uid_str,"04:A1:B2:C3");
  std::strcpy(sm_tag_values[TAG_FIELD_CARD_UIDS],"\"10:11:12:13, 04a1b2c3\"");
  editionPublishSpoolPad(false);
  assert(!sm_hw_uid_value[0] && nfc().valid(editionColorContext()) && !editionSpoolPad().calibrated);
  const auto tagged=editionColorContext();
  std::strcpy(sm_hw_uid_value,"04A1B2C3");
  sm_tag_values[TAG_FIELD_CARD_UIDS][0]='\0';
  editionPublishSpoolPad(false);
  assert(!tagged.matches(editionColorContext()));
  std::strcpy(sm_tag_values[TAG_FIELD_CARD_UIDS],"\"10:11:12:13, 04a1b2c3\"");
  editionPublishSpoolPad(false);
  const auto approved=review(nfc());
  const auto previous=nfc();
  editionInvalidateSpoolPad();
  editionPublishSpoolPad(false);
  noWrite(previous,approved);
  auto fresh=review(nfc());
  noWrite(nfc(),fresh,"FEDCBA");
  noWrite(nfc(),fresh);
  fresh=review(nfc());
  assert((complete(editionUpdateColor(nfc(),fresh,"ABCDEF"))["ok"] | false));
  noWrite(nfc(),fresh);
  assert(patches==1);
  duplicate=true;
  assert(!(complete(editionInspectColor(nfc(),"ABCDEF"))["ok"] | false));
  duplicate=false;

  tagPresent=false; editionPublishSpoolPad(false);
  const auto listing=complete(editionListColorSpools(0,0,"Ocean"));
  assert(listing["spools"].size()==4 && (listing["more"] | false));
  assert((complete(editionListColorSpools(0,16,""))["spools"][0]["id"] | 0)==16);
  const auto target=inventory();
  assert(!editionColorContext().uid[0] && target.valid(editionColorContext()));
  fresh=review(target);
  auto different=target; different.inventorySpool=17;
  noWrite(different,fresh);
  fresh=review(target);
  different=target; different.source=FilamentColorEdit::Source::Lcd;
  noWrite(different,fresh);
  fresh=review(target);
  ++accessRevision;
  noWrite(target,fresh);
  service=false;
  assert(!editionInspectColor(target,"ABCDEF"));
  service=true;
  fresh=review(target);
  now+=120000; editionPublishSpoolPad(false);
  noWrite(target,fresh);
  fresh=review(target); ++backendRevision;
  noWrite(target,fresh);
  fresh=review(target); ++color.id; editionPublishSpoolPad(false);
  noWrite(target,fresh);
  const auto live=inventory();
  fresh=review(live); extraLink=true;
  noWrite(live,fresh);
  extraLink=false;
  fresh=review(live); oldColor="EEEEEE";
  noWrite(live,fresh);
  fresh=review(live); filament=7;
  noWrite(live,fresh);
  filament=6;
  fresh=review(live); swapBeforeWrite=true;
  noWrite(live,fresh);
  fresh=review(live); archive=true;
  noWrite(live,fresh);
  archive=false;
  multiple=true;
  assert(!(complete(editionInspectColor(live,"ABCDEF"))["ok"] | false));
  multiple=false;
  sm_reachable=false;
  assert(!editionInspectColor(live,"ABCDEF"));
  sm_reachable=true;
  httpAvailable=false;
  assert(!strcmp(complete(editionInspectColor(live,"ABCDEF"))["message"] | "","Spoolman unavailable."));
  httpAvailable=true;
  const auto cancelled=review(live);
  assert(cancelled && patches==1);
  fresh=review(live);
  noWrite(live,cancelled);

  patchCode=422;
  assert(!strcmp(complete(editionUpdateColor(live,fresh,"ABCDEF"))["message"] | "",
                "Spoolman rejected the color update."));
  fresh=review(live); patchCode=-1; verification=false;
  assert(!strcmp(complete(editionUpdateColor(live,fresh,"ABCDEF"))["message"] | "",
                "Color update could not be verified. Check Spoolman."));
  verification=true;
  fresh=review(live);
  assert((complete(editionUpdateColor(live,fresh,"ABCDEF"))["ok"] | false));
  assert(patches==4);
  std::puts("PASS production color context, inventory, confirmation, PATCH and readback");
}
