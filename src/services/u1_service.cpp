#include "u1_service.h"
#include "edition_text.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <atomic>
#include <ctype.h>
#include <string.h>

#include "app/app_state.h"
#include "app/backend_switch.h"
#include "hardware/sd_logger.h"
#include "hardware/audio_feedback.h"
#include "services/backend.h"
#include "services/backend_http.h"
#include "services/prefs_store.h"
#include "services/backend_job.h"
#include "services/tag_uid.h"
#include "services/u1_assign.h"
#include "services/u1_rfid.h"
#include "services/wifi_manager.h"

namespace U1 {
namespace {

constexpr uint32_t pollMs = 3000;
constexpr uint32_t stockPollMs = 1000;
constexpr uint32_t assignPollMs = 2500;
constexpr uint32_t metadataMs = 45000;
constexpr uint32_t maxBackoffMs = 24000;
constexpr int maxBodyBytes = 16384;
constexpr uint16_t httpTimeoutMs = 1200;
constexpr uint16_t firmwareConfigHeaderMs = 8000;
constexpr uint32_t rfidConfirmationMs = 45000;
constexpr uint32_t rfidRefreshMs = 30000;
constexpr uint32_t rfidRetryMs = 20000;
constexpr uint32_t tagPresenceMs = 2200;
constexpr uint32_t assignTagMs = 900;
constexpr char query[] =
    "/printer/objects/query?webhooks=state&print_stats=state&toolhead=extruder"
    "&idle_timeout=state&virtual_sdcard=is_active&pause_resume=is_paused"
    "&print_task_config=filament_spool_id,extruder_map_table"
    "&AFC_lane%20E0=spool_id&AFC_lane%20E1=spool_id&AFC_lane%20E2=spool_id&AFC_lane%20E3=spool_id";
constexpr char afcKeys[][12] = {"AFC_lane E0", "AFC_lane E1", "AFC_lane E2", "AFC_lane E3"};

enum class Kind : uint8_t { Printer, Inventory, Spool, Rfid, KlipperRetry, SpoolLink, Eligibility, Assign };
enum class Check : uint8_t { Ok, Mode, Inventory, Tag, Printer, Changed, Worker };
struct RfidProof {
  bool completed = false;
  bool klipper = false;
  RfidFault fault = RfidFault::None;
  bool retry = false;
  uint32_t checkedAt = 0;
  uint32_t externalAt = 0;

  bool confirmed() const { return completed && fault == RfidFault::None; }
};

struct AssignRequest {
  char inventory[originSize]{};
  uint32_t manual = 0;  // identity of the confirmed spool, zero for NFC
  char tag[24]{};
  AssignTagKind tagKind = AssignTagKind::None;
  uint32_t epoch = 0;
  int channel = -1;
  int ids[channelCount]{};
  int mapping[channelCount]{};
  uint32_t externalAt = 0;
};

struct Job {
  Kind kind;
  uint32_t generation;
  char base[originSize];
  int id;
  AssignRequest request{};
  bool stock = false;
};

struct Answer {
  Job job{};
  int code = 0;
  Snapshot printer{};
  Channel spool{};
  uint32_t stackFree = 0;
  uint32_t checkedAt = 0;
  Check check = Check::Printer;
  RfidProof rfid{};
  Outcome outcome = Outcome::None;
  char reason[96]{};
};

struct NetworkTask {
  const char* name;
  uint32_t stackSize;
  QueueHandle_t jobs = nullptr;
  QueueHandle_t answers = nullptr;
  TaskHandle_t worker = nullptr;
  bool inFlight = false;
  bool discard = false;
};

Settings config;
Snapshot state;
char inventoryBase[originSize]{};
std::atomic<uint32_t> generation{0};
uint32_t nextPrinter = 0;
uint32_t nextInventory = 0;
uint32_t nextMetadata[channelCount]{};
uint32_t backoff = pollMs;
uint8_t metadataCursor = 0;
bool testPending = false;
bool wasWifi = false;
bool inventoryChecked = false;
NetworkTask printerTask{"u1-status", 8192};
NetworkTask inventoryTask{"u1-inventory", 8192};
NetworkTask rfidTask{"u1-rfid", 9216};
NetworkTask assignTask{"u1-assign", 10240};
NetworkTask* const readers[] = {&printerTask, &inventoryTask, &rfidTask};
uint32_t assignSequence = 0;
CandidateKey queuedStock[channelCount]{};
char stockAssignReason[96]{};

void logAssignMemory(const char* phase, const BackendMemory& memory) {
  logSDf("U1 Assign memory #%lu %s internal=%u largest=%u PSRAM=%u largest=%u",
         (unsigned long)assignSequence, phase, (unsigned)memory.internalFree,
         (unsigned)memory.internalLargest, (unsigned)memory.psramFree, (unsigned)memory.psramLargest);
}

char liveUid[24]{};
AssignTagKind liveTagKind = AssignTagKind::None;
uint32_t tagSeenAt = 0;
uint32_t tagGeneration = 0;
uint32_t candidateTagGeneration = 0;
uint32_t candidateBackendGeneration = 0;
Candidate currentCandidate;
std::atomic<uint32_t> dispatchEpoch{0};
std::atomic<uint32_t> dispatchTagSeen{0};
std::atomic<bool> dispatchTagValid{false};
uint32_t assigningEpoch = 0;
TagProof tagProof;
TimedCheck spoolLinkProof;
RfidProof rfidProof;
Outcome lastOutcome = Outcome::None;
Check lastCheck = Check::Ok;
RfidProof lastRfidStatus;
int lastChannel = -1;
int lastId = 0;
int lastPostCode = 0;
bool assignBusy = false;

bool due(uint32_t now, uint32_t limit) {
  return static_cast<int32_t>(now - limit) >= 0;
}

CandidateKey currentCandidateKey() {
  return {generation, dispatchEpoch.load(), candidate().spoolId};
}

bool currentTag(uint32_t now) {
  return dispatchTagValid.load() && now - dispatchTagSeen.load() <= assignTagMs;
}

// ArduinoJson reader with a total time and byte budget for a response body.
// BackendHttp already decodes chunked bodies and checks TLS for Spoolman.
struct BoundedReader {
  Stream& input;
  HTTPClient& http;
  uint32_t deadline;
  int left;
  uint8_t buffer[512]{};
  size_t pos = 0;
  size_t size = 0;
  int failure = -202;

  int read() {
    if (pos < size) return buffer[pos++];
    if (!left) return -1;
    while (!due(millis(), deadline)) {
      const int n = min(input.available(), min(left, static_cast<int>(sizeof(buffer))));
      if (n > 0) {
        input.setTimeout(20);
        const int received = input.readBytes(reinterpret_cast<char*>(buffer), n);
        if (received > 0) {
          size = received;
          left -= received;
          pos = 1;
          return buffer[0];
        }
      }
      if (!http.connected()) {
        failure = rfidBodyInterrupted;
        return -1;
      }
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    failure = rfidBodyTimeout;
    return -1;
  }

  size_t readBytes(char* out, size_t size) {
    size_t n = 0;
    for (; n < size; ++n) {
      const int c = read();
      if (c < 0) break;
      out[n] = static_cast<char>(c);
    }
    return n;
  }
};

void setupHttp(BackendHttp& http) {
  http.noPool();
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(1200);
  http.setTimeout(httpTimeoutMs);
}

int getJson(const char* base, const char* path, JsonDocument& doc, const JsonDocument& filter,
            int maxBytes = maxBodyBytes, uint32_t bodyMs = 1500, int* total = nullptr,
            uint16_t headerMs = httpTimeoutMs, bool detail = false) {
  BackendHttp http;
  setupHttp(http);
  if (!http.begin(String(base) + path)) return -1;
  http.addHeader("Cache-Control", "no-cache");
  if (total) {
    const char* headers[] = {"x-total-count"};
    http.collectHeaders(headers, 1);
  }
  if (headerMs != httpTimeoutMs) http.setTimeout(headerMs);
  const int code = http.GET();
  if (code != 200) return code;
  if (headerMs != httpTimeoutMs) http.setTimeout(httpTimeoutMs);
  const int size = http.getSize();
  if (size > maxBytes) return -201;
  if (total) {
    const String header = http.header("x-total-count");
    if (header.isEmpty() || header.length() > 4 || strspn(header.c_str(), "0123456789") != header.length())
      return -203;
    *total = header.toInt();
  }
  BoundedReader reader{http.getStream(), http, millis() + bodyMs, size < 0 ? maxBytes : size};
  const auto err = deserializeJson(doc, reader, DeserializationOption::Filter(filter));
  if (err) {
    if (detail) {
      const int fault = err == DeserializationError::IncompleteInput ||
                                err == DeserializationError::EmptyInput ? reader.failure : -202;
      Serial.printf("U1 RFID %s: %s, code %d, received %u bytes\n", path, err.c_str(),
                    fault, static_cast<unsigned>((size < 0 ? maxBytes : size) - reader.left));
      return fault;
    }
    return -202;
  }
  return code;
}

int readStock(const Job& job, Snapshot& out) {
  JsonDocument filter, doc;
  filter.set(true);
  const int code = getJson(job.base, "/v1/status?schema=2", doc, filter);
  if (code != 200) return code;
  if (!doc["online"].is<bool>()) return -203;
  out.stockBridgeAt = millis();
  out.stockBridgeOnline = doc["bridge_online"] | true;
  out.stockPrinterOnline = doc["printer_online"] | doc["online"].as<bool>();
  if (!out.stockBridgeOnline) out.stockPrinterOnline = false;
  if (!out.stockPrinterOnline) return 200;
  auto channels = doc["channels"].as<JsonArrayConst>();
  if (channels.size() != channelCount) return -203;
  out.idle = doc["printer_idle"] | (doc["idle"] | false);
  out.stockPending = doc["assignment_pending"] | false;
  out.stockMotionPending = doc["motion_pending"] | false;
  const bool legacyReady = (doc["idle"] | false) && (doc["inventory"] | false);
  out.stockReady = doc["assign_ready"] | legacyReady;
  for (int e = 0; e < channelCount; ++e) {
    auto entry = channels[e];
    if (!entry["spool_id"].is<int>() || entry["spool_id"].as<int>() < 0 ||
        !entry["editable"].is<bool>()) return -203;
    out.channel[e].spoolId = entry["spool_id"].as<int>();
    out.stockEditable[e] = entry["editable"].as<bool>();
    out.stockVerified[e] = entry["verified"] | false;
    auto& ch = out.channel[e];
    snprintf(ch.vendor, sizeof(ch.vendor), "%s", entry["vendor"] | "");
    snprintf(ch.material, sizeof(ch.material), "%s", entry["material"] | "");
    snprintf(ch.color, sizeof(ch.color), "%s", entry["color"] | "");
    if (!ch.spoolId && *ch.material) snprintf(ch.name, sizeof(ch.name), "%s", ch.material);
    out.mapping[e] = doc["tools"][e] | -1;
  }
  out.mappingComplete = mapTools(out.mapping, out.channel);
  out.active = doc["active"] | -1;
  snprintf(out.state, sizeof(out.state), "%s", doc["state"] | "");
  snprintf(out.klippy, sizeof(out.klippy), "ready");
  out.hasData = true;
  out.updatedAt = millis();
  return 200;
}

int readPrinter(const Job& job, Snapshot& out) {
  if (job.stock) return readStock(job, out);
  JsonDocument filter, doc;
  auto statusFilter = filter["result"]["status"];
  statusFilter["webhooks"]["state"] = true;
  statusFilter["print_stats"]["state"] = true;
  statusFilter["toolhead"]["extruder"] = true;
  statusFilter["print_task_config"]["filament_spool_id"] = true;
  statusFilter["print_task_config"]["extruder_map_table"] = true;
  for (const auto& key : afcKeys) statusFilter[key]["spool_id"] = true;
  statusFilter["idle_timeout"]["state"] = true;
  statusFilter["virtual_sdcard"]["is_active"] = true;
  statusFilter["pause_resume"]["is_paused"] = true;
  const int code = getJson(job.base, query, doc, filter);
  if (code != 200) return code;

  const JsonObjectConst status = doc["result"]["status"].as<JsonObjectConst>();
  const JsonArrayConst ids = status["print_task_config"]["filament_spool_id"].as<JsonArrayConst>();
  const JsonArrayConst mapping = status["print_task_config"]["extruder_map_table"].as<JsonArrayConst>();
  const char* klippy = status["webhooks"]["state"] | "";
  const char* print = status["print_stats"]["state"] | "";
  if (!*klippy || !*print || ids.size() < channelCount) return -203;
  snprintf(out.klippy, sizeof(out.klippy), "%s", klippy);
  snprintf(out.state, sizeof(out.state), "%s", print);
  out.idle = strcmp(status["idle_timeout"]["state"] | "", "Idle") == 0;
  auto sd = status["virtual_sdcard"]["is_active"];
  auto paused = status["pause_resume"]["is_paused"];
  out.sdIdle = sd.is<bool>() && !sd.as<bool>();
  out.notPaused = paused.is<bool>() && !paused.as<bool>();
  out.afcAgrees = true;
  for (int e = 0; e < channelCount; ++e) {
    if (!ids[e].is<int>() || ids[e].as<int>() < 0) return -203;
    out.channel[e].spoolId = ids[e].as<int>();
    out.channel[e].afcId = status[afcKeys[e]]["spool_id"].is<int>()
        ? status[afcKeys[e]]["spool_id"].as<int>() : -1;
    out.afcAgrees &= out.channel[e].afcId == out.channel[e].spoolId;
    out.mapping[e] = mapping[e].is<int>() ? mapping[e].as<int>() : -1;
  }
  out.mappingComplete = mapTools(out.mapping, out.channel);
  const char* active = status["toolhead"]["extruder"] | "";
  out.active = -1;
  for (int e = 0; e < channelCount; ++e) {
    constexpr const char* names[] = {"extruder", "extruder1", "extruder2", "extruder3"};
    if (strcmp(active, names[e]) == 0) out.active = e;
  }
  out.hasData = true;
  out.updatedAt = millis();
  return 200;
}

int readInventory(const Job& job) {
  JsonDocument filter, doc;
  filter["version"] = true;
  const int code = getJson(job.base, "/api/v1/info", doc, filter);
  return code == 200 && !doc["version"].is<const char*>() ? -203 : code;
}

int readSpool(const Job& job, Channel& out, bool requireActive = false) {
  char path[40];
  snprintf(path, sizeof(path), "/api/v1/spool/%d", job.id);
  JsonDocument filter, doc;
  filter["id"] = true;
  filter["archived"] = true;
  filter["remaining_weight"] = true;
  auto filament = filter["filament"];
  filament["name"] = true;
  filament["material"] = true;
  filament["color_hex"] = true;
  filament["multi_color_hexes"] = true;
  filament["vendor"]["name"] = true;
  const int code = getJson(job.base, path, doc, filter);
  if (code != 200) return code;
  if ((doc["id"] | -1) != job.id || !doc["filament"].is<JsonObject>()) return -203;
  if (requireActive && (!doc["archived"].is<bool>() || doc["archived"].as<bool>())) return 422;
  const auto f = doc["filament"];
  snprintf(out.name, sizeof(out.name), "%s", f["name"] | "");
  snprintf(out.vendor, sizeof(out.vendor), "%s", f["vendor"]["name"] | "");
  snprintf(out.material, sizeof(out.material), "%s", f["material"] | "");
  const char* color = f["color_hex"] | "";
  if (!*color) color = f["multi_color_hexes"] | "";
  if (strlen(color) >= 6 && strspn(color, "0123456789abcdefABCDEF") >= 6)
    memcpy(out.color, color, 6);
  out.archived = doc["archived"] | false;
  out.hasWeight = doc["remaining_weight"].is<float>();
  out.grams = doc["remaining_weight"] | 0.0f;
  out.metadata = true;
  out.metadataAt = millis();
  return 200;
}

RfidProof readKlipperRfid(const Job& job, uint32_t externalAt, bool canRetry) {
  JsonDocument filter, doc;
  filter["result"]["status"]["configfile"]["settings"]["fm175xx_reader"]["enabled"] = true;
  const int code = getJson(job.base, "/printer/objects/query?configfile=settings", doc, filter,
                           192 * 1024, 3500, nullptr, httpTimeoutMs, true);
  auto fault = rfidReadFault(code);
  if (fault == RfidFault::None) {
    const auto builtIn = doc["result"]["status"]["configfile"]["settings"]["fm175xx_reader"]["enabled"];
    if (!builtIn.is<bool>()) fault = RfidFault::Field;
    else if (builtIn.as<bool>()) fault = RfidFault::Configuration;
  }
  if (fault != RfidFault::None)
    Serial.printf("U1 Klipper RFID: code %d, fault %u\n", code, static_cast<unsigned>(fault));
  return {true, true, fault, canRetry && retryKlipperRead(code), millis(), externalAt};
}

RfidProof readExternalRfid(const Job& job) {
  // Firmware Config is served on the printer's web port, alongside Moonraker.
  const char* port = strchr(job.base + 7, ':');
  const String ui = port ? String(job.base).substring(0, port - job.base) : String(job.base);
  {
    JsonDocument filter, doc;
    auto entry = filter["snapmaker_components"]["items"][0];
    entry["id"] = entry["current"] = true;
    const int code = getJson(ui.c_str(), "/firmware-config/api/settings", doc, filter,
                             65536, 3500, nullptr, firmwareConfigHeaderMs, true);
    if (code != 200) {
      Serial.printf("U1 Firmware Config RFID: code %d\n", code);
      return {true, false, rfidReadFault(code), false, millis(), 0};
    }
    int matches = 0;
    const char* mode = "";
    for (auto item : doc["snapmaker_components"]["items"].as<JsonArrayConst>()) {
      if (strcmp(item["id"] | "", "rfid")) continue;
      mode = item["current"] | "";
      ++matches;
    }
    if (matches != 1 || !*mode) return {true, false, RfidFault::Field, false, millis(), 0};
    if (strcmp(mode, "external"))
      return {true, false, RfidFault::Configuration, false, millis(), 0};
  }
  // The UI setting may be saved before Klipper has loaded it.
  return readKlipperRfid(job, millis(), true);
}

const char* rfidStatusText(const RfidProof& proof) {
  if (!proof.completed) return "Waiting for RFID External check";
  switch (proof.fault) {
    case RfidFault::None: return "RFID External confirmed";
    case RfidFault::Timeout: return proof.klipper ? "Klipper RFID read timeout" : "Firmware Config RFID timeout";
    case RfidFault::Http: return proof.klipper ? "Klipper RFID HTTP error" : "Firmware Config RFID HTTP error";
    case RfidFault::Transport: return proof.klipper ? "Klipper RFID connection interrupted" : "Firmware Config RFID connection interrupted";
    case RfidFault::Parse: return proof.klipper ? "Klipper RFID invalid JSON" : "Firmware Config RFID invalid JSON";
    case RfidFault::Field: return proof.klipper ? "Klipper RFID enabled flag missing or invalid" : "Firmware Config RFID mode missing or invalid";
    case RfidFault::Configuration: return proof.klipper ? "Klipper built-in RFID reader is enabled" : "RFID mode differs from External";
  }
  return "RFID External unconfirmed";
}

bool spoolLinkReady(const Job& job) {
  {
    JsonDocument filter, doc;
    auto component = filter["result"]["config"]["spoollink"];
    component["server"] = component["tag_store"] = true;
    if (getJson(job.base, "/server/config", doc, filter) != 200) return false;
    auto active = doc["result"]["config"]["spoollink"];
    String server = active["server"] | "";
    server.trim();
    while (server.endsWith("/")) server.remove(server.length() - 1);
    String inventory = job.request.inventory;
    while (inventory.endsWith("/")) inventory.remove(inventory.length() - 1);
    if (server.indexOf("://") < 0) server = "http://" + server;
    if (server != inventory || (!job.request.manual && strcmp(active["tag_store"] | "", "card_uids"))) return false;
  }
  JsonDocument filter, doc;
  filter["result"]["spoolman_connected"] = true;
  return getJson(job.base, "/server/spoolman/status", doc, filter) == 200 &&
      (doc["result"]["spoolman_connected"] | false);
}

// SpoolLink strips outer quotes and whitespace and compares uppercase CSV tokens.
bool spoolLinkMatches(const char* raw, const char* hex) {
  const size_t hexLength = strlen(hex);
  const char* end = raw + strlen(raw);
  while (raw < end && isspace(static_cast<unsigned char>(*raw))) ++raw;
  while (end > raw && isspace(static_cast<unsigned char>(end[-1]))) --end;
  if (end - raw >= 2 && *raw == '"' && end[-1] == '"') {
    ++raw;
    --end;
  }
  while (raw < end) {
    const char* comma = static_cast<const char*>(memchr(raw, ',', end - raw));
    const char* stop = comma ? comma : end;
    while (raw < stop && isspace(static_cast<unsigned char>(*raw))) ++raw;
    while (stop > raw && isspace(static_cast<unsigned char>(stop[-1]))) --stop;
    if (static_cast<size_t>(stop - raw) == hexLength && strncasecmp(raw, hex, hexLength) == 0) return true;
    raw = comma ? comma + 1 : end;
  }
  return false;
}

bool uniqueActiveTag(const Job& job, const char* hex) {
  JsonDocument filter, doc;
  filter[0]["id"] = filter[0]["archived"] = filter[0]["extra"]["card_uids"] = true;
  int total = 0;
  if (getJson(job.request.inventory, "/api/v1/spool?allow_archived=true&limit=1000",
              doc, filter, 1024 * 1024, 4000, &total) != 200) return false;
  const JsonArrayConst spools = doc.as<JsonArrayConst>();
  // The version of SpoolLink under test limits its own lookup to 1000 entries.
  InventoryProof matches{total, job.id};
  if (!matches.complete(spools.size())) return false;
  for (const auto spool : spools) {
    auto raw = spool["extra"]["card_uids"];
    if (raw.isNull()) continue;
    if (!raw.is<const char*>()) return false;
    const char* list = raw.as<const char*>();
    if (!cardUidsContain(list, hex)) continue;
    const bool active = spool["archived"].is<bool>() && !spool["archived"].as<bool>();
    if (!matches.match(spoolLinkMatches(list, hex), active, spool["id"] | -1)) return false;
  }
  return matches.unique();
}

bool sameRequest(const Job& job, const Snapshot& s) {
  for (int e = 0; e < channelCount; ++e) {
    if (job.request.ids[e] != s.channel[e].spoolId || job.request.mapping[e] != s.mapping[e])
      return false;
  }
  return true;
}

// A manual assignment is independent of the reader, but is cancelled
// on a network or integration change just like a tag assignment.
bool sourceCurrent(const Job& job) {
  if (job.request.manual) return job.generation == generation;
  return currentTag(millis()) && dispatchEpoch.load() == job.request.epoch;
}

bool checkTag(const Job& job) {
  AssignUid uid;
  return sourceCurrent(job) && decodeTag(job.request.tag, job.request.tagKind, uid) &&
         uniqueActiveTag(job, uid.hex) && sourceCurrent(job);
}

Check checkAssign(Answer& reply) {
  const auto& job = reply.job;
  auto& printer = reply.printer;
  AssignUid uid;
  if (!job.request.manual) {
    if (!sourceCurrent(job) || !decodeTag(job.request.tag, job.request.tagKind, uid)) return Check::Tag;
    reply.rfid = readExternalRfid(job);
    if (reply.rfid.retry) {
      vTaskDelay(pdMS_TO_TICKS(klipperRetryMs));
      if (!sourceCurrent(job)) return Check::Tag;
      reply.rfid = readKlipperRfid(job, reply.rfid.externalAt, false);
    }
    if (!reply.rfid.confirmed()) return Check::Mode;
  }
  if (!spoolLinkReady(job)) return Check::Inventory;
  if (!job.request.manual && !uniqueActiveTag(job, uid.hex)) return Check::Tag;
  if (readPrinter(job, printer) != 200 || !readyForAssign(printer, millis())) return Check::Printer;
  if (!sameRequest(job, printer) || !canUseChannel(printer, job.request.channel, job.id))
    return Check::Changed;
  return sourceCurrent(job) ? Check::Ok : Check::Tag;
}

int sendAssignment(const Job& job, const Snapshot& printer, const Channel& spool) {
  JsonDocument doc;
  doc["channel"] = job.request.channel;
  if (job.request.manual) {
    // Native SpoolLink application without a card scan or a UID binding.
    auto info = doc["info"].to<JsonObject>();
    const uint32_t rgb = *spool.color ? strtoul(spool.color, nullptr, 16) : 0xffffff;
    info["SPOOL_ID"] = job.id;
    info["VENDOR"] = *spool.vendor ? spool.vendor : "Generic";
    info["MAIN_TYPE"] = spool.material;
    info["SUB_TYPE"] = "";
    info["RGB_1"] = rgb;
    info["ARGB_COLOR"] = 0xff000000u | rgb;
    info["ALPHA"] = 255;
    info["COLOR_NUMS"] = 1;
    info["OFFICIAL"] = true;
  } else {
    AssignUid uid;
    if (!decodeTag(job.request.tag, job.request.tagKind, uid)) return 0;
    auto card = doc["info"]["CARD_UID"].to<JsonArray>();
    for (size_t i = 0; i < uid.length; ++i) card.add(uid.bytes[i]);
    if (card.size() != uid.length) return 0;
  }
  if (doc.overflowed()) return 0;
  String body;
  if (serializeJson(doc, body) != measureJson(doc)) return 0;
  BackendHttp http;
  setupHttp(http);
  if (!http.begin(String(job.base) + (job.request.manual ? "/printer/spoollink/set" : detectPath))) return 0;
  http.addHeader("Content-Type", "application/json");
  if (!readyForAssign(printer, millis()) || !sourceCurrent(job)) return 0;
  return http.POST(body);
}

void runStockAssignment(Answer& reply) {
  const auto& job = reply.job;
  AssignUid uid;
  reply.outcome = Outcome::NotSent;
  reply.check = Check::Tag;
  if (!sourceCurrent(job) ||
      (!job.request.manual && !decodeTag(job.request.tag, job.request.tagKind, uid))) return;
  reply.check = Check::Printer;
  const int e = job.request.channel;
  if (readStock(job, reply.printer) != 200 || !reply.printer.stockReady ||
      !reply.printer.stockEditable[e]) return;
  reply.check = Check::Changed;
  if (!sourceCurrent(job)) return;
  JsonDocument payload;
  payload["channel"] = e;
  payload["spool_id"] = job.id;
  if (job.request.manual) payload["manual"] = true;
  else payload["uid"] = uid.hex;
  payload["inventory"] = job.request.inventory;
  payload["previous_spool_id"] = job.request.ids[e];
  String body;
  serializeJson(payload, body);
  BackendHttp http;
  setupHttp(http);
  http.setTimeout(8000);
  if (!http.begin(String(job.base) + "/v1/assign/prepare") || !sourceCurrent(job)) return;
  http.addHeader("Content-Type", "application/json");
  reply.code = http.POST(body);
  JsonDocument prepared;
  if (deserializeJson(prepared, http.getString())) return;
  if (reply.code != 200) {
    snprintf(reply.reason, sizeof(reply.reason), "%s", prepared["error"] | "");
    return;
  }
  const char* token = prepared["token"] | "";
  if (strlen(token) != 32 || !sourceCurrent(job)) return;
  http.end();
  payload.clear();
  payload["token"] = token;
  body = "";
  serializeJson(payload, body);
  http.setTimeout(12000);
  if (!http.begin(String(job.base) + "/v1/assign") || !sourceCurrent(job)) return;
  http.addHeader("Content-Type", "application/json");
  reply.code = http.POST(body);
  JsonDocument result;
  const bool decoded = !deserializeJson(result, http.getString());
  if (decoded && reply.code != 200)
    snprintf(reply.reason, sizeof(reply.reason), "%s", result["error"] | "");
  const bool confirmed = reply.code == 200 && decoded && (result["ok"] | false) &&
      (result["channel"] | -1) == e && (result["spool_id"] | 0) == job.id;
  http.end();
  reply.check = Check::Ok;
  reply.outcome = confirmed ? Outcome::Verified : Outcome::Unknown;
  if (confirmed) {
    Snapshot observation;
    if (readStock(job, observation) == 200) reply.printer = observation;
  }
}

// Exclude weight, which legitimately changes during a print.
uint32_t spoolIdentity(const Channel& spool) {
  uint32_t hash = 2166136261u;
  for (const char* field : {spool.vendor, spool.material, spool.name, spool.color}) {
    for (const char* c = field; *c; ++c) hash = (hash ^ uint8_t(*c)) * 16777619u;
    hash *= 16777619u;
  }
  return hash ? hash : 1;
}

int lookupById(const char* inventory, int id, Channel& spool) {
  Job lookup{Kind::Spool, generation, {}, id};
  snprintf(lookup.base, sizeof(lookup.base), "%s", inventory);
  spool = Channel{};
  const int code = readSpool(lookup, spool, true);
  if (code != 200) return code;
  if (!*spool.material) return 422;
  spool.spoolId = id;
  return 200;
}

void runAssignment(Answer& reply) {
  const auto& job = reply.job;
  if (job.request.manual &&
      (lookupById(job.request.inventory, job.id, reply.spool) != 200 ||
       spoolIdentity(reply.spool) != job.request.manual || !sourceCurrent(job))) {
    reply.check = Check::Inventory;
    reply.outcome = Outcome::NotSent;
    return;
  }
  if (job.stock) { runStockAssignment(reply); return; }
  reply.check = checkAssign(reply);
  reply.outcome = Outcome::NotSent;
  if (reply.check != Check::Ok) return;
  const Snapshot before = reply.printer;
  const uint32_t sentAt = millis();
  reply.outcome = dispatchOnce(before, reply.printer, job.request.channel, job.id, reply.code,
      [&]() { return sendAssignment(job, before, reply.spool); },
      [&](Snapshot& observation) {
        while (millis() - sentAt < verifyAssignMs) {
          vTaskDelay(pdMS_TO_TICKS(240));
          if (millis() - sentAt >= verifyAssignMs) break;
          if (readPrinter(job, observation) == 200) return millis() - sentAt < verifyAssignMs;
        }
        return false;
      });
  if (reply.outcome == Outcome::NotSent) reply.check = Check::Tag;
}

void workerLoop(void* context) {
  auto& task = *static_cast<NetworkTask*>(context);
  Job job{};
  while (xQueueReceive(task.jobs, &job, portMAX_DELAY) == pdTRUE) {
    Answer answer{};
    answer.job = job;
    switch (job.kind) {
      case Kind::Printer: answer.code = readPrinter(job, answer.printer); break;
      case Kind::Inventory: answer.code = readInventory(job); break;
      case Kind::Spool: answer.code = readSpool(job, answer.spool); break;
      case Kind::Rfid: answer.rfid = readExternalRfid(job); break;
      case Kind::KlipperRetry: answer.rfid = readKlipperRfid(job, job.request.externalAt, false); break;
      case Kind::SpoolLink: answer.check = spoolLinkReady(job) ? Check::Ok : Check::Inventory; break;
      case Kind::Eligibility: answer.check = checkTag(job) ? Check::Ok : Check::Tag; break;
      case Kind::Assign: runAssignment(answer); break;
    }
    answer.checkedAt = millis();
    answer.stackFree = uxTaskGetStackHighWaterMark(nullptr);
    xQueueOverwrite(task.answers, &answer);
  }
  vTaskDelete(nullptr);
}

bool startWorker(NetworkTask& task) {
  if (task.worker) return true;
  if (!task.jobs) task.jobs = xQueueCreate(1, sizeof(Job));
  if (!task.answers) task.answers = xQueueCreate(1, sizeof(Answer));
  return task.jobs && task.answers &&
         xTaskCreatePinnedToCore(workerLoop, task.name, task.stackSize, &task,
                                 tskIDLE_PRIORITY + 1, &task.worker, 0) == pdPASS;
}

bool submitJob(const Job& job) {
  NetworkTask* task = &inventoryTask;
  switch (job.kind) {
    case Kind::Printer: task = &printerTask; break;
    case Kind::Rfid:
    case Kind::KlipperRetry: task = &rfidTask; break;
    case Kind::Assign: task = &assignTask; break;
    default: break;
  }
  if (task->inFlight || !startWorker(*task)) return false;
  task->inFlight = xQueueSend(task->jobs, &job, 0) == pdTRUE;
  return task->inFlight;
}

bool submit(Kind kind, const char* base, int id = 0) {
  Job job{kind, generation, {}, id};
  job.stock = config.stock;
  snprintf(job.base, sizeof(job.base), "%s", base);
  if (kind == Kind::KlipperRetry) job.request.externalAt = rfidProof.externalAt;
  return submitJob(job);
}

bool submitCheck(Kind kind, int id = 0, int channel = -1, uint32_t manual = 0) {
  Job job{kind, generation, {}, id};
  job.stock = config.stock;
  snprintf(job.base, sizeof(job.base), "%s", config.stock ? config.bridge : config.origin);
  snprintf(job.request.inventory, sizeof(job.request.inventory), "%s", inventoryBase);
  snprintf(job.request.tag, sizeof(job.request.tag), "%s", liveUid);
  job.request.tagKind = liveTagKind;
  job.request.epoch = dispatchEpoch.load();
  job.request.channel = channel;
  job.request.manual = manual;
  if (kind == Kind::Assign) {
    for (int e = 0; e < channelCount; ++e) {
      job.request.ids[e] = state.channel[e].spoolId;
      job.request.mapping[e] = state.mapping[e];
    }
  }
  return submitJob(job);
}

void copyMetadata(Channel& to, const Channel& from) {
  const int spool = to.spoolId, afc = to.afcId;
  const uint8_t logical = to.logicalMask;
  to = from;
  to.spoolId = spool;
  to.afcId = afc;
  to.logicalMask = logical;
}

// Keep U1 fields when the verified Spoolman record lacks a value.
void mergeStockMetadata(Channel& to, const Channel& from) {
  const Channel native = to;
  copyMetadata(to, from);
  if (!*from.vendor) memcpy(to.vendor, native.vendor, sizeof(to.vendor));
  if (!*from.material) memcpy(to.material, native.material, sizeof(to.material));
  if (!*from.color) memcpy(to.color, native.color, sizeof(to.color));
}

void applyPrinter(Snapshot& printer, int code, uint32_t now) {
  if (config.stock) {
    state.stockBridgeAt = printer.stockBridgeAt;
    state.stockBridgeOnline = code == 200 && printer.stockBridgeOnline;
    state.stockPrinterOnline = code == 200 && printer.stockPrinterOnline;
    if (code == 200 && !printer.stockPrinterOnline) {
      state.printer = Link::Offline;
      state.printerCode = code;
      nextPrinter = now + stockPollMs;
      return;
    }
  }
  if (code != 200) {
    state.printerCode = code;
    state.printer = code == -203 ? Link::Incompatible : Link::Offline;
    backoff = min(maxBackoffMs, backoff * 2);
    nextPrinter = now + backoff;
    return;
  }
  for (int e = 0; e < channelCount; ++e) {
    auto& incoming = printer.channel[e];
    if (incoming.spoolId != state.channel[e].spoolId) nextMetadata[e] = now;
    for (const auto& previous : state.channel) {
      if (previous.spoolId == incoming.spoolId && previous.metadata) {
        if (!config.stock) copyMetadata(incoming, previous);
        else if (printer.stockVerified[e]) mergeStockMetadata(incoming, previous);
        else if (*incoming.material) snprintf(incoming.name, sizeof(incoming.name), "%s", incoming.material);
        break;
      }
    }
  }
  printer.printer = Link::Online;
  printer.printerCode = code;
  printer.inventory = state.inventory;
  printer.inventoryCode = state.inventoryCode;
  printer.workerStackFree = state.workerStackFree;
  state = printer;
  if (config.stock && lastOutcome == Outcome::Unknown && !state.stockPending &&
      lastChannel >= 0 && lastChannel < channelCount && state.stockVerified[lastChannel] &&
      state.channel[lastChannel].spoolId == lastId) {
    lastOutcome = Outcome::Verified;
  }
  backoff = pollMs;
  nextPrinter = now + (config.stock ? stockPollMs :
      config.experimentalAssign && candidate().spoolId > 0 ? assignPollMs : pollMs);
}

void apply(Answer& reply, uint32_t now) {
  if (reply.job.generation == generation && reply.rfid.completed)
    rfidProof = reply.rfid;
  if (reply.job.kind == Kind::Assign) {
    if (reply.outcome != Outcome::None) Audio::result(reply.outcome == Outcome::Verified);
    assignBusy = false;
    logAssignMemory("finished", backendJobMemory());
    lastOutcome = reply.outcome;
    lastCheck = reply.check;
    lastRfidStatus = reply.rfid;
    lastPostCode = reply.code;
    if (reply.job.stock) snprintf(stockAssignReason, sizeof(stockAssignReason), "%s", reply.reason);
    tagProof = TagProof{};
    if (reply.job.generation == generation) {
      if (reply.printer.hasData) applyPrinter(reply.printer, 200, now);
      state.workerStackFree = reply.stackFree;
      nextPrinter = now;
    }
    return;
  }
  if (reply.job.generation != generation) return;
  state.workerStackFree = reply.stackFree;
  if (reply.job.kind == Kind::Rfid || reply.job.kind == Kind::KlipperRetry) return;
  if (reply.job.kind == Kind::SpoolLink) {
    spoolLinkProof = {true, reply.check == Check::Ok, reply.checkedAt};
    return;
  }
  if (reply.job.kind == Kind::Eligibility) {
    const CandidateKey checked{reply.job.generation, reply.job.request.epoch, reply.job.id};
    tagProof.accept({checked, {true, reply.check == Check::Ok, reply.checkedAt}},
                    currentCandidateKey());
    return;
  }
  if (reply.job.kind == Kind::Printer) {
    applyPrinter(reply.printer, reply.code, now);
    return;
  }

  state.inventoryCode = reply.code;
  const bool reachedSpoolman = reply.code == 200 ||
      (reply.job.kind == Kind::Spool && reply.code == 404);
  state.inventory = reachedSpoolman ? Link::Online :
      (reply.code == -203 ? Link::Incompatible : Link::Offline);
  if (reply.job.kind == Kind::Inventory) {
    inventoryChecked = reachedSpoolman;
    nextInventory = now + (reachedSpoolman ? metadataMs : maxBackoffMs);
    return;
  }
  for (int e = 0; e < channelCount; ++e) {
    auto& ch = state.channel[e];
    if (ch.spoolId != reply.job.id) continue;
    if (reply.code == 200 && (!config.stock || state.stockVerified[e])) {
      if (config.stock) mergeStockMetadata(ch, reply.spool);
      else copyMetadata(ch, reply.spool);
    }
    if (reply.code == 404) {
      const auto mapped = ch.logicalMask;
      const int afc = ch.afcId;
      ch = Channel{};
      ch.spoolId = reply.job.id;
      ch.afcId = afc;
      ch.logicalMask = mapped;
    }
    nextMetadata[e] = now + (reachedSpoolman ? metadataMs : maxBackoffMs);
  }
}

void collect(NetworkTask& task, uint32_t now) {
  if (!task.inFlight) return;
  Answer reply;
  if (xQueueReceive(task.answers, &reply, 0) != pdTRUE) return;
  task.inFlight = false;
  if (!task.discard) apply(reply, now);
  task.discard = false;
}

void resetSnapshot(uint32_t now) {
  ++generation;
  ++dispatchEpoch;
  state = Snapshot{};
  for (auto& queued : queuedStock) queued = CandidateKey{};
  stockAssignReason[0] = 0;
  state.printer = config.enabled ? Link::Waiting : Link::Disabled;
  state.inventory = config.enabled ? Link::Waiting : Link::Disabled;
  nextPrinter = nextInventory = now;
  for (auto& deadline : nextMetadata) deadline = now;
  backoff = pollMs;
  inventoryChecked = false;
  rfidProof = RfidProof{};
  tagProof = TagProof{};
  spoolLinkProof = TimedCheck{};
}

} // namespace

bool normalizeOrigin(const char* input, char (&out)[originSize]) {
  out[0] = '\0';
  if (strncmp(input, "http://", 7) != 0) return false;
  size_t len = strlen(input);
  if (len && input[len - 1] == '/') --len;
  if (len <= 7 || len >= sizeof(out)) return false;
  const char* authority = input + 7;
  const char* end = input + len;
  const char* p = authority;
  for (; p < end && *p != ':'; ++p) {
    const unsigned char c = *p;
    if (!isalnum(c) && c != '.' && c != '-') return false;
  }
  if (p == authority) return false;
  if (p < end) {
    ++p;
    if (p == end || end - p > 5) return false;
    unsigned port = 0;
    for (; p < end; ++p) {
      if (*p < '0' || *p > '9') return false;
      port = port * 10 + (*p - '0');
    }
    if (!port || port > 65535) return false;
  }
  memcpy(out, input, len);
  out[len] = '\0';
  return true;
}

void load() {
  const String stored = prefsGetString("u1_config");
  const String stock = prefsGetString("u1_stock");
  if (stock.length() > 2 && stock[1] == '|' &&
      normalizeOrigin(stock.c_str() + 2, config.bridge)) config.stock = stock[0] == '1';
  if (stored.length() >= 2 && stored[1] == '|' &&
      ((stored.length() == 2 && config.stock) || normalizeOrigin(stored.c_str() + 2, config.origin))) {
    config.enabled = stored[0] == '1';
    config.experimentalAssign = config.enabled && *config.origin &&
        prefsGetString("u1_assign") == config.origin;
  }
  resetSnapshot(millis());
}

bool save(bool enabled, const char* origin, bool experimentalAssign) {
  return saveIntegration(enabled, origin, experimentalAssign, config.stock, config.bridge);
}

bool saveIntegration(bool enabled, const char* origin, bool experimentalAssign,
                     bool stock, const char* bridge) {
  if (assignBusy || ((config.stock || stock) && backendJobState() != BJS_IDLE)) return false;
  Settings next;
  if (*origin && !normalizeOrigin(origin, next.origin)) return false;
  if (*bridge && !normalizeOrigin(bridge, next.bridge)) return false;
  if ((stock && !*next.bridge) || (enabled && !stock && !*next.origin)) return false;
  next.stock = stock;
  if (config.stock != stock || strcmp(config.bridge, next.bridge)) {
    const String record = String(stock ? "1|" : "0|") + next.bridge;
    if (!prefsPutString("u1_stock", record.c_str())) return false;
    config.stock = stock;
    memcpy(config.bridge, next.bridge, sizeof(config.bridge));
    testPending = false;
    lastOutcome = Outcome::None;
    forgetTag();
    resetSnapshot(millis());
  }
  next.enabled = enabled;
  next.experimentalAssign = enabled && experimentalAssign && *next.origin;
  if (config.enabled != next.enabled || strcmp(config.origin, next.origin)) {
    // An opt-in for one printer must not carry over to a changed integration.
    if (!prefsPutString("u1_assign", "-")) return false;
    config.experimentalAssign = false;
    lastOutcome = Outcome::None;
    const String record = String(enabled ? "1|" : "0|") + next.origin;
    if (!prefsPutString("u1_config", record.c_str())) return false;
    config.enabled = next.enabled;
    memcpy(config.origin, next.origin, sizeof(config.origin));
    testPending = false;
    forgetTag();
    resetSnapshot(millis());
  }
  if (config.experimentalAssign != next.experimentalAssign) {
    if (!prefsPutString("u1_assign", next.experimentalAssign ? next.origin : "-")) return false;
    config.experimentalAssign = next.experimentalAssign;
    ++dispatchEpoch;
    tagProof = TagProof{};
    spoolLinkProof = TimedCheck{};
    if (!next.experimentalAssign) lastOutcome = Outcome::None;
  }
  return true;
}

bool testConnection() {
  if (!*(config.stock ? config.bridge : config.origin) || !wifiManagerIsConnected()) return false;
  testPending = true;
  state.printer = Link::Waiting;
  return true;
}

void tick() {
  if (!config.enabled && !testPending && !printerTask.inFlight && !inventoryTask.inFlight &&
      !rfidTask.inFlight && !assignTask.inFlight) return;
  const uint32_t now = millis();
  const bool wifi = wifiManagerIsConnected();
  const char* base = backendMode() == BACKEND_SPOOLMAN ? backendBaseUrl() : "";
  if (strlen(base) <= 7) base = "";
  if (strcmp(base, inventoryBase) != 0) {
    snprintf(inventoryBase, sizeof(inventoryBase), "%s", base);
    resetSnapshot(now);
    forgetTag();
  }
  // Invalidate a response that was queued before the connection went away.
  if (wifi != wasWifi) {
    ++generation;
    ++dispatchEpoch;
    nextPrinter = nextInventory = now;
    inventoryChecked = false;
    rfidProof = RfidProof{};
    tagProof = TagProof{};
    spoolLinkProof = TimedCheck{};
    if (!wifi) forgetTag();
    wasWifi = wifi;
  }
  if (assignBusy && dispatchEpoch.load() == assigningEpoch && !candidate().spoolId)
    ++dispatchEpoch;
  for (auto* reader : readers) collect(*reader, now);
  collect(assignTask, now);
  if (!wifi) {
    state.stockBridgeOnline = state.stockPrinterOnline = false;
    if (config.enabled) state.printer = state.inventory = Link::Offline;
    return;
  }
  if (assignBusy) return;
  if (config.stock) {
    for (int e = 0; e < channelCount; ++e) {
      const auto queued = queuedStock[e];
      queuedStock[e] = CandidateKey{};
      if (queued.spoolId > 0 && queued == currentCandidateKey() && requestAssign(e)) return;
    }
  }
  if (!printerTask.inFlight && (testPending || (config.enabled && due(now, nextPrinter)))) {
    if (submit(Kind::Printer, config.stock ? config.bridge : config.origin)) testPending = false;
    else {
      state.printer = Link::Offline;
      state.printerCode = -204;
      nextPrinter = now + pollMs;
      testPending = false;
    }
  }
  if (!config.enabled) return;
  if (!*inventoryBase) {
    state.inventory = Link::Disabled;
    return;
  }
  const auto current = currentCandidateKey();
  const bool printerOnline = !stale(now);
  const bool canPrepare = (config.stock || config.experimentalAssign) && inventoryChecked && printerOnline &&
      state.inventory == Link::Online &&
      (config.stock || (lastOutcome != Outcome::Unknown && lastOutcome != Outcome::Conflict));
  const bool presented = canPrepare && current.spoolId > 0 &&
      currentTag(now) && (config.stock ? state.stockReady : readyForAssign(state, now));
  const uint32_t rfidInterval = rfidProof.confirmed() ? rfidRefreshMs : rfidRetryMs;
  // The slow configuration probe runs independently of printer status and tag checks.
  if (!config.stock && canPrepare && !rfidTask.inFlight) {
    if (klipperRetryDue(rfidProof.retry, now, rfidProof.externalAt, rfidProof.checkedAt, rfidConfirmationMs))
      submit(Kind::KlipperRetry, config.origin);
    else if (!rfidProof.completed || (presented && now - rfidProof.checkedAt >= rfidInterval))
      submit(Kind::Rfid, config.origin);
  }
  if (inventoryTask.inFlight) return;
  if (!config.stock && presented && tagProof.refreshDue(current, now) &&
      submitCheck(Kind::Eligibility, current.spoolId)) return;
  if (!config.stock && canPrepare && (!spoolLinkProof.completed ||
      (presented && spoolLinkProof.refreshDue(now))) && submitCheck(Kind::SpoolLink)) return;
  if (due(now, nextInventory)) {
    if (!submit(Kind::Inventory, inventoryBase)) nextInventory = now + pollMs;
    return;
  }
  if (!inventoryChecked || !printerOnline) return;
  for (int i = 0; i < channelCount; ++i) {
    const int e = (metadataCursor + i) % channelCount;
    const int id = state.channel[e].spoolId;
    if (id <= 0 || !due(now, nextMetadata[e])) continue;
    metadataCursor = (e + 1) % channelCount;
    if (!submit(Kind::Spool, inventoryBase, id)) nextMetadata[e] = now + pollMs;
    break;
  }
}

const Settings& settings() { return config; }
const Snapshot& snapshot() { return state; }
bool stale(uint32_t now) {
  return !state.hasData || state.printer != Link::Online || now - state.updatedAt > staleMs;
}

const char* linkText(Link link) {
  switch (link) {
    case Link::Disabled: return "Off";
    case Link::Waiting: return "Checking";
    case Link::Online: return "Online";
    case Link::Offline: return "Offline";
    case Link::Incompatible: return "Incompatible";
  }
  return "?";
}

void formatTools(uint8_t mask, char (&out)[12]) {
  size_t n = 0;
  for (int t = 0; t < channelCount; ++t) {
    if (!(mask & (1 << t))) continue;
    if (n) out[n++] = '/';
    out[n++] = 'T';
    out[n++] = '0' + t;
  }
  if (!n) out[n++] = '-';
  out[n] = '\0';
}

void noteTag(const char* uid, AssignTagKind kind) {
  if (!config.enabled) return;
  AssignUid decoded;
  if (!decodeTag(uid, kind, decoded)) {
    forgetTag();
    return;
  }
  if (liveTagKind != kind || strcmp(liveUid, uid)) {
    snprintf(liveUid, sizeof(liveUid), "%s", uid);
    liveTagKind = kind;
    ++tagGeneration;
    ++dispatchEpoch;
  }
  tagSeenAt = millis();
  dispatchTagSeen.store(tagSeenAt);
  dispatchTagValid.store(true);
}

void noteTagMiss() {
  if (dispatchTagValid.exchange(false)) ++dispatchEpoch;
}

void forgetTag() {
  noteTagMiss();
  if (*liveUid) ++tagGeneration;
  liveUid[0] = '\0';
  liveTagKind = AssignTagKind::None;
  currentCandidate = Candidate{};
}

void noteCandidate(const char* uid, AssignTagKind kind, int id, const char* name) {
  if (!config.enabled || kind != liveTagKind || id <= 0) return;
  AssignUid live;
  if (!decodeTag(liveUid, kind, live)) return;
  char normalized[24];
  tagUidNormalize(uid, normalized, sizeof(normalized));
  if (strcmp(live.hex, normalized)) return;
  if (currentCandidate.spoolId != id) ++dispatchEpoch;
  currentCandidate.spoolId = id;
  snprintf(currentCandidate.name, sizeof(currentCandidate.name), "%s", name);
  candidateTagGeneration = tagGeneration;
  candidateBackendGeneration = backendGeneration();
}

Candidate candidate() {
  if (!config.enabled || !tag_present || !nfc_ok || !wifi_ok ||
      backendMode() != BACKEND_SPOOLMAN || tagFieldEffective() != TAG_FIELD_CARD_UIDS ||
      !sm_found || sm_archived || sm_id != currentCandidate.spoolId || sm_dup_count != 1 ||
      !*liveUid || millis() - tagSeenAt > tagPresenceMs ||
      candidateTagGeneration != tagGeneration || candidateBackendGeneration != backendGeneration())
    return {};
  return currentCandidate;
}

bool assignAllowed(int channel) {
  const uint32_t now = millis();
  const auto current = currentCandidateKey();
  if (config.stock) {
    return config.enabled && !stale(now) && state.stockPrinterOnline && state.stockReady &&
        current.spoolId > 0 && currentTag(now) && channel >= 0 && channel < channelCount;
  }
  const AssignGate gate{
      config.enabled && config.experimentalAssign, !assignBusy,
      onlineForAssign(state),
      currentTag(now),
      tagProof.valid(current, now) && spoolLinkProof.valid(now) &&
          rfidProof.confirmed() && now - rfidProof.externalAt < rfidConfirmationMs,
      lastOutcome != Outcome::Unknown && lastOutcome != Outcome::Conflict};
  return allowAssign(gate, state, now, channel, current.spoolId);
}

static bool startAssign(int channel, int id, uint32_t manual) {
  if (config.stock) stockAssignReason[0] = 0;
  const auto before = backendJobMemory();
  if (id <= 0 || !submitCheck(Kind::Assign, id, channel, manual)) {
    lastOutcome = Outcome::NotSent;
    lastCheck = Check::Worker;
    return false;
  }
  assigningEpoch = dispatchEpoch.load();
  assignBusy = true;
  // A read begun before the write must not overwrite the result of the write.
  for (auto* reader : readers) reader->discard = reader->inFlight;
  lastChannel = channel;
  lastId = id;
  lastPostCode = 0;
  ++assignSequence;
  logAssignMemory("before", before);
  logAssignMemory("queued", backendJobMemory());
  return true;
}

bool requestAssign(int channel) {
  if (!assignAllowed(channel)) {
    if ((config.stock || config.experimentalAssign) && !assignBusy &&
        lastOutcome != Outcome::Unknown && lastOutcome != Outcome::Conflict) {
      lastOutcome = Outcome::NotSent;
      lastCheck = Check::Changed;
    }
    return false;
  }
  if (config.stock && assignBusy) {
    queuedStock[channel] = currentCandidateKey();
    return true;
  }
  return startAssign(channel, candidate().spoolId, 0);
}

struct Preview {
  uint32_t ticket, at, version, identity;
  int channel, id, previous;
};
static Preview previews[2]{};
static uint32_t nextTicket = 0;

bool assignByIdAllowed(int channel, int id) {
  if (!config.enabled || !*inventoryBase || assignBusy || channel < 0 ||
      channel >= channelCount || id < 1 || id > 999999 || stale(millis())) return false;
  if (config.stock) return state.stockReady && state.stockPrinterOnline && state.stockEditable[channel];
  return config.experimentalAssign && onlineForAssign(state) && readyForAssign(state, millis()) &&
      lastOutcome != Outcome::Unknown && lastOutcome != Outcome::Conflict &&
      canUseChannel(state, channel, id);
}

int previewById(int channel, int id, bool web, Channel& spool, uint32_t& ticket) {
  Preview& p = previews[web];
  ticket = p.ticket = 0;
  if (!assignByIdAllowed(channel, id)) return 409;
  const int code = lookupById(inventoryBase, id, spool);
  if (code != 200) return code;
  if (++nextTicket == 0) ++nextTicket;
  ticket = nextTicket;
  p = {ticket, millis(), generation, spoolIdentity(spool), channel, id, state.channel[channel].spoolId};
  return 200;
}

bool confirmById(int channel, int id, bool web, uint32_t ticket) {
  const Preview p = previews[web];
  if (!ticket || p.ticket != ticket || p.channel != channel || p.id != id) return false;
  previews[web].ticket = 0;
  if (p.version != generation || millis() - p.at > 90000 || !assignByIdAllowed(channel, id) ||
      p.previous != state.channel[channel].spoolId) return false;
  return startAssign(channel, id, p.identity);
}

bool assigning() { return assignBusy; }

int stockWeight(const char* inventory, int spool, float remaining, float gross,
                const char* lastUsed, uint32_t timeoutMs) {
  BackendHttp http;
  setupHttp(http);
  http.setTimeout(timeoutMs);
  if (!config.stock || !*config.bridge || !http.begin(String(config.bridge) + "/v1/weight"))
    return -1;
  JsonDocument payload;
  payload["spool_id"] = spool;
  payload["inventory"] = inventory;
  payload["remaining_weight"] = roundf(remaining);
  if (gross >= 0.0f) payload["gross_weight"] = gross;
  if (lastUsed && *lastUsed) payload["last_used"] = lastUsed;
  String body;
  serializeJson(payload, body);
  http.addHeader("Content-Type", "application/json");
  return http.POST(body);
}

const char* externalRfidStatus() {
  if (config.stock) {
    if (state.printer == Link::Disabled) return "Off";
    if (state.printer == Link::Waiting) return "Checking";
    return state.stockBridgeOnline && millis() - state.stockBridgeAt <= staleMs
        ? "Stock Bridge online" : "Stock Bridge unavailable";
  }
  if (rfidProof.confirmed() && millis() - rfidProof.externalAt >= rfidConfirmationMs)
    return "RFID External confirmation expired";
  return rfidStatusText(rfidProof);
}

void assignStatus(char (&text)[96], bool localize) {
  const auto display = [localize](const char* text) { return localize ? editionText(text) : text; };
  text[0] = '\0';
  if (!config.stock && !config.experimentalAssign) return;
  if (assignBusy) {
    snprintf(text, sizeof(text), display("Assigning... E%d"), lastChannel);
    return;
  }
  if (config.stock && *stockAssignReason) {
    snprintf(text, sizeof(text), display("Assign failed: %s"), display(stockAssignReason));
    return;
  }
  switch (lastOutcome) {
    case Outcome::Verified:
      snprintf(text, sizeof(text), display("E%d assigned #%d"), lastChannel, lastId);
      return;
    case Outcome::Conflict:
      snprintf(text, sizeof(text), display("E%d: assignment conflict. Check U1."), lastChannel);
      return;
    case Outcome::Unknown:
      snprintf(text, sizeof(text), display("E%d: result unknown (%d). Check U1."), lastChannel, lastPostCode);
      return;
    default: break;
  }
  const char* reason = "";
  Check check = Check::Ok;
  const bool rejected = lastOutcome == Outcome::NotSent &&
      !(lastCheck == Check::Mode && rfidProof.confirmed());
  if (rejected) {
    check = lastCheck;
  } else {
    const auto current = currentCandidateKey();
    if (current.spoolId > 0) {
      if (!config.stock && !rfidProof.confirmed()) check = Check::Mode;
      else if (config.stock && !stale(millis()) && !state.stockReady) check = Check::Inventory;
      else if (config.stock ? stale(millis()) : !readyForAssign(state, millis())) check = Check::Printer;
      else if (!config.stock && spoolLinkProof.completed && !spoolLinkProof.ok) check = Check::Inventory;
      else if (tagProof.candidate == current && tagProof.check.completed && !tagProof.check.ok)
        check = Check::Tag;
    }
  }
  switch (check) {
    case Check::Mode:
      reason = rejected ? rfidStatusText(lastRfidStatus) : externalRfidStatus();
      break;
    case Check::Inventory:
      reason = config.stock ? "Spoolman unavailable." : "SpoolLink / Spoolman is unconfirmed";
      break;
    case Check::Tag: reason = "Active NFC link is unconfirmed"; break;
    case Check::Printer: reason = config.stock ? "U1 offline" : "Waiting for U1"; break;
    case Check::Changed: reason = "U1 channels or mapping changed"; break;
    case Check::Worker: reason = "Assign network task unavailable"; break;
    case Check::Ok: break;
  }
  if (rejected) snprintf(text, sizeof(text), display("Assign blocked: %s"), display(reason));
  else if (*reason) snprintf(text, sizeof(text), "%s", display(reason));
}

} // namespace U1
