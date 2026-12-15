#include <ArduinoJson.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifndef _MSC_VER
#include <strings.h>
#else
#define strncasecmp _strnicmp
#endif

#define FILAMENT_HUB_U1 1
#include "services/backend.h"
#include "services/tag_field.h"
#include "services/tag_uid.h"
#include "services/u1_assign.h"
#include "services/u1_rfid.h"
#include "services/u1_service.h"

// Model just the dependencies used by the production snippets. The HTTP
// double returns wire JSON and records the actual serialized request.
class String : public std::string {
 public:
  using std::string::string;
  String() = default;
  String(std::string value) : std::string(value) {}
  String substring(size_t start, size_t end) const { return substr(start,end-start); }
  void trim() {
    const auto first=find_first_not_of(" \t\r\n");
    if (first==npos) { clear(); return; }
    assign(substr(first,find_last_not_of(" \t\r\n")-first+1));
  }
  bool endsWith(const char* suffix) const {
    const size_t n=strlen(suffix);
    return size()>=n && compare(size()-n,n,suffix)==0;
  }
  bool isEmpty() const { return empty(); }
  bool startsWith(const std::string& prefix) const { return find(prefix)==0; }
  int indexOf(const char* part) const { return find(part)==npos ? -1 : static_cast<int>(find(part)); }
  void remove(size_t index) { erase(index); }
  int toInt() const { return std::atoi(c_str()); }
  size_t write(uint8_t byte) { push_back(static_cast<char>(byte)); return 1; }
  size_t write(const uint8_t* data,size_t n) { append(reinterpret_cast<const char*>(data),n); return n; }
};

uint8_t tagFieldEffective() { return TAG_FIELD_CARD_UIDS; }
const char* editionText(const char* text) { return text; }

namespace {
uint32_t clockMs=10000;
unsigned long millis() { return clockMs; }
void vTaskDelay(uint32_t ms) { clockMs+=ms; }
#define pdMS_TO_TICKS(ms) (ms)
constexpr int HTTPC_DISABLE_FOLLOW_REDIRECTS=0;
using std::min;
using QueueHandle_t=void*;
using TaskHandle_t=void*;
struct { template<class... Args> void printf(const char*, Args...) {} } Serial;

bool tag_present=true, nfc_ok=true, wifi_ok=true, sm_found=true, sm_archived=false;
int sm_id=46, sm_dup_count=1;
uint32_t backendGeneration() { return 1; }

int slot=3;
constexpr const char* printerOrigin="http://printer.invalid:7125";
constexpr const char* inventoryOrigin="http://spoolman.invalid";
constexpr const char* bridgeOrigin="http://bridge.invalid:8095";
constexpr const char* snapUid="00:ab:00:FF";
constexpr const char* ntagUid="00:ab:00:FF:12:34:56";
struct FakeApi {
  const char* list="\"00AB00FF\"";
  bool manual=false, changed=false, paused=false;
  bool duplicate=false, archived=false, totalMismatch=false;
  bool external=true, builtIn=false, connected=true, printing=false, wrongMapping=false, afcMismatch=false;
  bool removeDuringCheck=false, replaceDuringCheck=false, removeBeforePost=false;
  bool verify=true;
  int postCode=200, posts=0, readbacks=0;
  int prepared=0, committed=0;
  bool removeAfterPrepare=false;
  bool stockIntent=false, legacyStockStatus=false;
  std::string body;
} api;

class Stream {
 public:
  std::string body;
  size_t offset=0;
  int available() const { return static_cast<int>(body.size()-offset); }
  void setTimeout(int) {}
  size_t readBytes(char* out,size_t n) {
    n=min(n,body.size()-offset);
    memcpy(out,body.data()+offset,n);
    offset+=n;
    return n;
  }
};

class HTTPClient {
  String url;
  Stream stream;
  int total=0;
 public:
  bool begin(const String& address) {
    url=address;
    if (api.removeBeforePost && url==String(printerOrigin)+U1::detectPath) U1::noteTagMiss();
    return true;
  }
  void noPool() {}
  void setReuse(bool) {}
  void setFollowRedirects(int) {}
  void setConnectTimeout(int) {}
  void setTimeout(int) {}
  void addHeader(const char*, const char*) {}
  void end() {}
  String getString() { return stream.body; }
  void collectHeaders(const char*[],size_t) {}
  int getSize() const { return static_cast<int>(stream.body.size()); }
  bool connected() const { return stream.available()>0; }
  Stream& getStream() { return stream; }
  String header(const char* key) {
    assert(!strcmp(key,"x-total-count"));
    return std::to_string(total);
  }
  int GET() {
    JsonDocument doc;
    if (url==String(bridgeOrigin)+"/v1/status?schema=2") {
      doc["online"]=true;
      doc["idle"]=!api.printing;
      doc["inventory"]=true;
      if (!api.legacyStockStatus) {
        doc["printer_idle"]=!api.printing;
        doc["assign_ready"]=true;
        doc["assignment_pending"]=api.stockIntent;
      }
      doc["active"]=0;
      doc["state"]=api.printing ? "printing" : "standby";
      for (int e=0;e<U1::channelCount;++e) {
        doc["channels"][e]["spool_id"]=e==slot && api.committed ? sm_id : 0;
        doc["channels"][e]["editable"]=true;
        doc["channels"][e]["verified"]=true;
      }
    } else if (url=="http://printer.invalid/firmware-config/api/settings") {
      auto item=doc["snapmaker_components"]["items"][0];
      item["id"]="rfid"; item["current"]=api.external ? "external" : "snapmaker";
    } else if (url==String(printerOrigin)+"/printer/objects/query?configfile=settings") {
      doc["result"]["status"]["configfile"]["settings"]["fm175xx_reader"]["enabled"]=api.builtIn;
    } else if (url==String(printerOrigin)+"/server/config") {
      doc["result"]["config"]["spoollink"]["server"]=inventoryOrigin;
      doc["result"]["config"]["spoollink"]["tag_store"]="card_uids";
    } else if (url==String(printerOrigin)+"/server/spoolman/status") {
      doc["result"]["spoolman_connected"]=api.connected;
      if (api.removeDuringCheck) U1::noteTagMiss();
      if (api.replaceDuringCheck) U1::noteTag(ntagUid,U1::AssignTagKind::Ntag);
    } else if (url==String(inventoryOrigin)+"/api/v1/spool/"+std::to_string(sm_id)) {
      doc["id"]=sm_id;
      doc["archived"]=api.archived;
      auto f=doc["filament"];
      f["material"]=api.changed ? "PLA" : "PETG";
      f["vendor"]["name"]="Jayo";
      f["color_hex"]="004FA6";
      f["name"]="Blue";
    } else if (url==String(inventoryOrigin)+"/api/v1/spool?allow_archived=true&limit=1000") {
      doc[0]["id"]=sm_id;
      doc[0]["archived"]=api.archived;
      doc[0]["extra"]["card_uids"]=api.list;
      total=1;
      if (api.duplicate) {
        doc[1]["id"]=99;
        doc[1]["archived"]=true;
        doc[1]["extra"]["card_uids"]=api.list;
        ++total;
      }
      if (api.totalMismatch) ++total;
    } else if (url.startsWith(String(printerOrigin)+"/printer/objects/query?webhooks=")) {
      if (api.posts) ++api.readbacks;
      auto s=doc["result"]["status"];
      s["webhooks"]["state"]="ready";
      s["print_stats"]["state"]=api.paused ? "paused" : api.printing ? "printing" : "standby";
      s["toolhead"]["extruder"]="extruder";
      s["idle_timeout"]["state"]=api.printing ? "Printing" : "Idle";
      s["virtual_sdcard"]["is_active"]=api.printing;
      s["pause_resume"]["is_paused"]=api.paused;
      for (int e=0;e<U1::channelCount;++e) {
        const int id=e==slot && api.posts && api.verify ? sm_id : 0;
        s["print_task_config"]["filament_spool_id"][e]=id;
        s["print_task_config"]["extruder_map_table"][e]=api.wrongMapping ? 0 : e;
        const String afc=String("AFC_lane E")+std::to_string(e);
        s[afc.c_str()]["spool_id"]=api.afcMismatch ? -1 : id;
      }
    } else {
      assert(false && "Unmocked GET");
      return 404;
    }
    serializeJson(doc,stream.body);
    return 200;
  }
  int POST(const String& data) {
    if (url==String(bridgeOrigin)+"/v1/assign/prepare") {
      ++api.prepared;
      JsonDocument doc;
      assert(!deserializeJson(doc,data));
      assert((doc["channel"]|-1)==slot && (doc["spool_id"]|0)==sm_id);
      if (api.manual) assert((doc["manual"]|false) && doc["uid"].isUnbound());
      else assert(!strcmp(doc["uid"]|"","00AB00FF") && doc["manual"].isUnbound());
      assert(!strcmp(doc["inventory"]|"",inventoryOrigin));
      stream.body="{\"token\":\"00000000111111112222222233333333\"}";
      if (api.removeAfterPrepare) U1::noteTagMiss();
      return 200;
    }
    if (url==String(bridgeOrigin)+"/v1/assign") {
      ++api.committed;
      JsonDocument doc;
      assert(!deserializeJson(doc,data));
      assert(!strcmp(doc["token"]|"","00000000111111112222222233333333"));
      doc.clear();
      doc["ok"]=true; doc["channel"]=slot; doc["spool_id"]=sm_id;
      serializeJson(doc,stream.body);
      return 200;
    }
    if (api.manual) {
      assert(url==String(printerOrigin)+"/printer/spoollink/set");
      JsonDocument doc;
      assert(!deserializeJson(doc,data) && (doc["channel"]|-1)==slot);
      auto info=doc["info"];
      assert((info["SPOOL_ID"]|-1)==sm_id && info["CARD_UID"].isUnbound());
      assert((info["RGB_1"]|-1)==0x004FA6 && !strcmp(info["MAIN_TYPE"]|"","PETG"));
    } else assert(url==String(printerOrigin)+U1::detectPath);
    ++api.posts;
    api.body=data;
    return api.postCode;
  }
};
using BackendHttp=HTTPClient;

constexpr size_t NFC_UID_MAX=10;
constexpr uint8_t NFC_KEY_A=0;
bool auth=true, found=true;
unsigned authAttempts=0;
std::array<uint8_t,4> selected{0,171,0,255};
bool deriveSnapmakerKeys(const uint8_t*,uint8_t (&keys)[16][6]) {
  std::memset(keys,0,sizeof keys);
  return true;
}
bool nfcReadPassiveTarget(uint8_t* uid,uint8_t* length,uint16_t) {
  if (!found) return false;
  memcpy(uid,selected.data(),selected.size()); *length=4; return true;
}
bool nfcReadMifareSector(int sector,uint8_t*,uint8_t* uid,uint8_t (*)[16],uint8_t keyType) {
  assert(sector==0 && keyType==NFC_KEY_A && !memcmp(selected.data(),uid,4));
  ++authAttempts;
  return auth;
}
#include "snapmaker_assign_probe.inc"
}

namespace U1 {
namespace {
#include "u1_assign_setup.inc"
void logAssignMemory(const char*, int) {}
int backendJobMemory() { return 0; }
Job queued;
bool submitJob(const Job& job) {
  queued=job;
  return true;
}
#include "u1_assign_paths.inc"
String nvsOrigin, nvsAssign, nvsStock;
String prefsGetString(const char* key) {
  if (!strcmp(key,"u1_config")) return nvsOrigin;
  if (!strcmp(key,"u1_assign")) return nvsAssign;
  assert(!strcmp(key,"u1_stock"));
  return nvsStock;
}
constexpr int BJS_IDLE=0;
int backendJobState() { return BJS_IDLE; }
bool prefsPutString(const char* key, const char* value) {
  if (!strcmp(key,"u1_config")) nvsOrigin=value;
  else if (!strcmp(key,"u1_assign")) nvsAssign=value;
  else if (!strcmp(key,"u1_stock")) nvsStock=value;
  else return false;
  return true;
}
}
#include "u1_settings_load.inc"
#include "u1_assign_public.inc"

namespace {
void init() {
  api={}; clockMs=10000;
  config={};
  config.enabled=config.experimentalAssign=true;
  snprintf(config.origin,sizeof config.origin,"%s",printerOrigin);
  snprintf(inventoryBase,sizeof inventoryBase,"%s",inventoryOrigin);
  sm_dup_count=1; sm_archived=false;
  assignBusy=false; lastOutcome=Outcome::None;
  tagProof={}; rfidProof={}; spoolLinkProof={};
  forgetTag();
  submitCheck(Kind::Printer);
  state={};
  assert(readPrinter(queued,state)==200);
  state.printer=state.inventory=Link::Online;
}

void present(const char* text,AssignTagKind kind) {
  noteTag(text,kind);
  noteCandidate(text,kind,sm_id,"Fixture");
  assert(candidate().spoolId==sm_id);
}

bool ready() {
  submitCheck(Kind::Eligibility,sm_id);
  const auto current=currentCandidateKey();
  tagProof.accept({current,{true,checkTag(queued),millis()}},current);
  if (!config.stock) {
    spoolLinkProof={true,spoolLinkReady(queued),millis()};
    rfidProof=readExternalRfid(queued);
  }
  return assignAllowed(slot);
}

Answer dispatch() {
  Answer result;
  result.job=queued;
  runAssignment(result);
  return result;
}

void exactPayload(std::initializer_list<int> expected) {
  JsonDocument doc;
  assert(api.posts==1 && api.readbacks>0 && !deserializeJson(doc,api.body));
  assert(doc.size()==2 && (doc["channel"] | -1)==slot);
  assert(doc["info"].size()==1 && doc["info"]["CARD_UID"].size()==expected.size());
  size_t i=0;
  for (const int byte:expected) assert((doc["info"]["CARD_UID"][i++] | -1)==byte);
}
}

void testAssignApi() {
  config={};
  nvsOrigin=String("1|")+printerOrigin;
  nvsAssign=printerOrigin;
  load();
  assert(config.enabled && config.experimentalAssign && !config.stock);
  assert(!strcmp(config.origin,printerOrigin));
  assert(saveIntegration(true,printerOrigin,true,true,bridgeOrigin));
  config={};
  load();
  assert(config.stock && config.enabled && !strcmp(config.origin,printerOrigin));
  assert(submitCheck(Kind::Printer) && queued.stock && !strcmp(queued.base,bridgeOrigin));
  Snapshot stockSample;
  assert(readPrinter(queued,stockSample)==200);
  applyPrinter(stockSample,200,millis());
  assert(!strcmp(externalRfidStatus(),"Stock Bridge online"));
  clockMs+=staleMs+1;
  assert(stale(millis()) && !strcmp(externalRfidStatus(),"Stock Bridge unavailable"));
  assert(saveIntegration(true,printerOrigin,true,false,bridgeOrigin));
  config={};
  load();
  assert(!config.stock && config.experimentalAssign && !strcmp(config.bridge,bridgeOrigin));
  assert(!state.hasData && !state.stockBridgeOnline);
  assert(submitCheck(Kind::Printer) && !queued.stock && !strcmp(queued.base,printerOrigin));
  std::puts("PASS save, reload, STOCK/PAXX12 routing and link expiry");
  config={};
  nvsOrigin="1|";
  nvsAssign="";
  nvsStock=String("1|")+bridgeOrigin;
  load();
  assert(config.enabled && config.stock && !config.experimentalAssign);
  assert(!strcmp(config.bridge,bridgeOrigin));
  std::puts("PASS legacy PAXX12 NVS and separate STOCK boot settings");
  init();
  uint8_t original[]={0,171,0,255};
  assert(verifySnapmakerAssignTag(original,4));
  present(snapUid,AssignTagKind::Snapmaker);
  assert(ready() && requestAssign(slot));
  assert(dispatch().outcome==Outcome::Verified);
  exactPayload({0,171,0,255});

  init();
  api.list="\"12345678, 00AB00FF123456\"";
  present(ntagUid,AssignTagKind::Ntag);
  assert(ready() && requestAssign(slot));
  assert(dispatch().outcome==Outcome::Verified);
  exactPayload({0,171,0,255,18,52,86});

  init();
  auth=false;
  assert(!verifySnapmakerAssignTag(original,4));
  auth=true;
  ++selected[3];
  const unsigned before=authAttempts;
  assert(!verifySnapmakerAssignTag(original,4) && !verifySnapmakerAssignTag(original,7));
  assert(authAttempts==before);
  --selected[3];
  found=false;
  assert(!verifySnapmakerAssignTag(original,4) && authAttempts==before);
  found=true;
  noteTag(snapUid,AssignTagKind::None);
  noteCandidate(snapUid,AssignTagKind::Snapmaker,sm_id,"Fixture");
  assert(!candidate().spoolId && !assignAllowed(slot));
  noteTag(ntagUid,AssignTagKind::Ntag);
  noteCandidate(ntagUid,AssignTagKind::Snapmaker,sm_id,"Fixture");
  assert(!candidate().spoolId);
  noteCandidate(snapUid,AssignTagKind::Ntag,sm_id,"Fixture");
  assert(!candidate().spoolId);

  for (int i=0;i<5;++i) {
    init(); present(snapUid,AssignTagKind::Snapmaker);
    switch (i) {
      case 0: api.list="\"12345678\""; break;
      case 1: api.duplicate=true; break;
      case 2: api.archived=true; break;
      case 3: api.list="\"00:AB:00:FF\""; break;
      case 4: api.totalMismatch=true; break;
    }
    assert(!ready() && !assignAllowed(slot) && api.posts==0);
  }
  init(); present(snapUid,AssignTagKind::Snapmaker);
  sm_dup_count=2;
  assert(!candidate().spoolId && !assignAllowed(slot));

  for (int i=0;i<9;++i) {
    init(); present(snapUid,AssignTagKind::Snapmaker);
    assert(ready());
    if (i==0) {
      noteTagMiss(); assert(!assignAllowed(slot)); continue;
    }
    if (i==1) {
      noteTag(ntagUid,AssignTagKind::Ntag); assert(!assignAllowed(slot)); continue;
    }
    if (i==2) {
      state.updatedAt-=assignFreshMs+1; assert(!assignAllowed(slot)); continue;
    }
    assert(requestAssign(slot));
    switch (i) {
      case 3: api.removeDuringCheck=true; break;
      case 4: api.replaceDuringCheck=true; break;
      case 5: api.external=false; break;
      case 6: api.builtIn=true; break;
      case 7:
        api.printing=true;
        assert(dispatch().outcome==Outcome::Verified && api.posts==1);
        continue;
      case 8: api.wrongMapping=true; break;
    }
    assert(dispatch().outcome==Outcome::NotSent && api.posts==0);
  }
  init(); present(snapUid,AssignTagKind::Snapmaker);
  assert(ready() && requestAssign(slot));
  api.afcMismatch=true;
  assert(dispatch().outcome==Outcome::NotSent && api.posts==0);

  init(); present(snapUid,AssignTagKind::Snapmaker);
  assert(ready() && requestAssign(slot));
  api.removeBeforePost=true;
  assert(dispatch().outcome==Outcome::NotSent && api.posts==0);

  init(); present(snapUid,AssignTagKind::Snapmaker);
  assert(ready());
  clockMs+=assignTagMs+1;
  assert(!assignAllowed(slot) && api.posts==0);

  init(); present(snapUid,AssignTagKind::Snapmaker);
  assert(ready() && requestAssign(slot));
  api.verify=false;
  assert(dispatch().outcome==Outcome::Unknown);
  exactPayload({0,171,0,255});
  std::puts("PASS production Snapmaker probe, candidate, UID payload, API preflight and AFC readback");

  for (int i=0;i<2;++i) {
    init();
    config.stock=true;
    config.experimentalAssign=false;
    snprintf(config.bridge,sizeof config.bridge,"%s",bridgeOrigin);
    submitCheck(Kind::Printer);
    assert(readPrinter(queued,state)==200 && state.stockReady);
    present(snapUid,AssignTagKind::Snapmaker);
    assert(ready() && requestAssign(slot));
    api.removeAfterPrepare=i==1;
    const auto result=dispatch();
    assert(api.prepared==1 && api.posts==0);
    if (i==1) assert(result.outcome==Outcome::NotSent && api.committed==0);
    else assert(result.outcome==Outcome::Verified && api.committed==1);
  }
  init();
  config.stock=true;
  snprintf(config.bridge,sizeof config.bridge,"%s",bridgeOrigin);
  submitCheck(Kind::Printer);
  api.stockIntent=true;
  Snapshot observation;
  assert(readPrinter(queued,observation)==200 && observation.idle &&
         observation.stockPending && observation.stockReady);
  lastOutcome=Outcome::Unknown; lastChannel=slot; lastId=sm_id; lastPostCode=409;
  applyPrinter(observation,200,millis());
  char assignment[96];
  assignStatus(assignment);
  assert(strstr(assignment,"unknown"));
  present(snapUid,AssignTagKind::Snapmaker);
  assert(assignAllowed(slot));
  api.printing=true;
  observation={};
  assert(readPrinter(queued,observation)==200 && !observation.idle && observation.stockReady);
  api.printing=false;
  api.stockIntent=false;
  api.committed=1;
  observation={};
  assert(readPrinter(queued,observation)==200);
  applyPrinter(observation,200,millis());
  assignStatus(assignment);
  assert(lastOutcome==Outcome::Verified && strstr(assignment,"assigned #46"));
  api.legacyStockStatus=true;
  assert(readPrinter(queued,state)==200 && state.stockReady);
  api.printing=true;
  assert(readPrinter(queued,state)==200 && !state.stockReady);
  std::puts("PASS production STOCK API prepare/commit, idle, active print and pending replacement, legacy fallback");
  Channel spool;
  uint32_t ticket;
  for (bool stock : {false,true}) for (bool web : {false,true}) {
    init();
    api.manual=true; api.external=false; api.builtIn=true;
    api.printing=true; api.paused=web;
    config.stock=stock;
    snprintf(config.bridge,sizeof config.bridge,"%s",bridgeOrigin);
    submitCheck(Kind::Printer);
    assert(readPrinter(queued,state)==200);
    assert(!candidate().spoolId && previewById(slot,sm_id,web,spool,ticket)==200);
    assert(ticket && !strcmp(spool.name,"Blue") && !api.posts && !api.prepared);
    assert(!confirmById(0,sm_id,web,ticket) && !confirmById(slot,sm_id+1,web,ticket));
    assert(!confirmById(slot,sm_id,!web,ticket));
    assert(confirmById(slot,sm_id,web,ticket));
    assert(!confirmById(slot,sm_id,web,ticket));
    assert(dispatch().outcome==Outcome::Verified);
    assert(stock ? api.committed==1 && !api.posts : api.posts==1 && !api.prepared);
  }
  init(); api.manual=true;
  assert(previewById(4,sm_id,false,spool,ticket)==409);
  api.archived=true;
  assert(previewById(slot,sm_id,false,spool,ticket)==422);
  api.archived=false;
  assert(previewById(slot,sm_id,false,spool,ticket)==200);
  clockMs+=90001; state.updatedAt=clockMs;
  assert(!confirmById(slot,sm_id,false,ticket));
  assert(previewById(slot,sm_id,false,spool,ticket)==200);
  assert(confirmById(slot,sm_id,false,ticket));
  api.changed=true;
  assert(dispatch().outcome==Outcome::NotSent && !api.posts);
  std::puts("PASS manual ID, E3 LCD and Web, printing/paused, no tag, preview expiry and change");
}
} // namespace U1

namespace {
bool byId = false;
bool idSpoolActive() { return byId; }
namespace Audio {
enum class Event { Error };
void play(Event) { assert(false && "unexpected LCD error"); }
}
int padChannel=-1, padId=0;
void showSpoolIdPad(void (*done)(int), int channel, int id) {
  assert(!done);
  padChannel=channel;
  padId=id;
}
#include "u1_assign_lcd.inc"

void testLcdSelection() {
  using namespace U1;
  for (bool stock : {false,true}) for (int id : {40,41,42}) for (slot=0;slot<4;++slot) {
    init();
    sm_id=id; sm_dup_count=0; tag_present=nfc_ok=false;
    api.manual=true; api.printing=true; api.paused=slot%2;
    config.stock=stock;
    snprintf(config.bridge,sizeof config.bridge,"%s",bridgeOrigin);
    submitCheck(Kind::Printer);
    assert(readPrinter(queued,state)==200);
    byId=false; // Retained display after a scan is not a manual selection.
    assert(!lcdAssignAllowed(slot,selectedSpoolId()));
    byId=true;
    sm_archived=true;
    assert(!lcdAssignAllowed(slot,selectedSpoolId()));
    sm_archived=false;
    state.printer=Link::Offline;
    assert(!lcdAssignAllowed(slot,selectedSpoolId()));
    state.printer=Link::Online;
    if (stock) {
      state.stockEditable[slot]=false;
      assert(!lcdAssignAllowed(slot,selectedSpoolId()));
      state.stockEditable[slot]=true;
    } else {
      config.experimentalAssign=false;
      assert(!lcdAssignAllowed(slot,selectedSpoolId()));
      config.experimentalAssign=true;
    }
    assert(!assignAllowed(slot) && lcdAssignAllowed(slot,selectedSpoolId()));
    padChannel=-1; padId=0;
    assignFromLcd(slot);
    assert(padChannel==slot && padId==id && !api.posts && !api.prepared);
    Channel spool;
    uint32_t ticket;
    assert(previewById(slot,id,false,spool,ticket)==200);
    assert(confirmById(slot,id,false,ticket));
    assert(!lcdAssignAllowed(slot,selectedSpoolId()));
    assert(dispatch().outcome==Outcome::Verified);
    assert(stock ? api.committed==1 && !api.posts : api.posts==1 && !api.prepared);
  }
  std::puts("PASS LCD ID 40/41/42, E0-E3, STOCK/PAXX12, no NFC, protected and offline states");
}
}

int main() { U1::testAssignApi(); testLcdSelection(); }
