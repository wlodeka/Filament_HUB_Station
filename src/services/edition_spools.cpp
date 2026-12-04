#ifdef FILAMENT_HUB_U1
#include "edition_spools.h"

#include <ctype.h>
#include <esp_random.h>
#include <math.h>

#include "app/app_state.h"
#include "app/backend_switch.h"
#include "hardware/audio_feedback.h"
#include "services/backend.h"
#include "services/backend_job.h"
#include "services/spoolman_api.h"
#include "services/tag_field.h"
#include "services/tag_uid.h"
#include "services/spool_cache.h"
#include "hardware/scale_state.h"
#include "app/app_loop.h"
#include "ui/spoolman_lookup.h"
#ifdef SPOOLMANSCALE_GUITION
#include "hardware/as7341.h"
#include "optical_color.h"
#include "web/web_access.h"
#include "web/web_server.h"
#endif

namespace {
EditionSpoolRequest job;
char base[sizeof(cfg_spoolman_base)];
uint32_t serial = 0, pending = 0, generation = 0;
struct Answer { uint32_t id = 0; String json; };
Answer createAnswer, optionsAnswer;
#ifdef SPOOLMANSCALE_GUITION
Answer colorAnswer, colorListAnswer;
FilamentColorEdit::Target colorTarget;
struct ColorState {
  uint32_t measurement = 0, revision = 0, updated = 0;
};
ColorState colorState;
struct ColorReview {
  FilamentColorEdit::Target target;
  FilamentColorEdit::Inventory uses;
  int filament = 0;
  char old[7]{}, next[7]{};
  String name, vendor, material;
  uint32_t token = 0, expires = 0, gen = 0, revision = 0, access = 0;
};
ColorReview review;
uint32_t colorToken = 0, colorRevision = 0, colorAccess = 0;
#endif
// An unacknowledged POST may still be committing. Keep it blocked until a
// subsequent GET proves the record exists during this boot.
EditionSpoolRequest uncertain;
enum class CreateStep { None, Vendor, Filament, Spool };
CreateStep awaiting = CreateStep::None;
constexpr int pageSize = 6;
portMUX_TYPE padMux = portMUX_INITIALIZER_UNLOCKED;
EditionSpoolPad pad;
bool current();
#ifdef SPOOLMANSCALE_GUITION
ColorState readColorState() {
  portENTER_CRITICAL(&padMux);
  const auto state = colorState;
  portEXIT_CRITICAL(&padMux);
  return state;
}

void publishColorState() {
  const auto& result = Color::result();
  const bool valid = Spectrum::reading().present && Color::calibrated() &&
      !Color::busy() && !Spectrum::reading().busy && !otaWebUploadActive() &&
      FilamentColorEdit::validHex(result.hex);
  const ColorState state{valid ? result.id : 0, Color::correctionRevision(), millis()};
  portENTER_CRITICAL(&padMux);
  colorState = state;
  portEXIT_CRITICAL(&padMux);
}
#endif

bool padMatches(const EditionSpoolRequest& req) {
  if (!req.uid[0]) return !req.measured;
  const auto seen = editionSpoolPad();
  return seen.placement == req.placement && strcmp(seen.uid, req.uid) == 0 &&
         millis() - seen.updated <= 1000 &&
         (!req.measured || (seen.calibrated && seen.stable && fabsf(seen.gross - req.gross) <= 1));
}

bool uidFree(const char* uid, int owner) {
  JsonDocument filter(backendJobJsonAllocator()), rows(backendJobJsonAllocator());
  filter[0]["id"] = filter[0]["extra"]["card_uids"] = true;
  char hex[24];
  tagUidNormalize(uid, hex, sizeof(hex));
  for (int offset = 0; ; offset += 50) {
    const String path = String("/api/v1/spool?allow_archived=true&sort=id:asc&limit=50&offset=") + offset;
    if (!current() || spoolmanGetJson(base, path.c_str(), rows, 5000, &filter) != 200 ||
        !rows.is<JsonArrayConst>()) return false;
    for (auto row : rows.as<JsonArrayConst>()) {
      const auto list = row["extra"]["card_uids"];
      if (list.isNull()) continue;
      if (!list.is<const char*>()) return false;
      if ((row["id"] | 0) != owner && cardUidsContain(list.as<const char*>(), hex)) return false;
    }
    if (rows.size() < 50) return true;
    rows.clear();
  }
}

bool between(float value, float min, float max) { return isfinite(value) && value >= min && value <= max; }

template<size_t N>
bool field(JsonObjectConst json, const char* key, char (&out)[N]) {
  String value = json[key] | "";
  value.trim();
  if (!value.length() || value.length() >= N) return false;
  memcpy(out, value.c_str(), value.length() + 1);
  return true;
}

void post(const char* path, JsonDocument& body, JsonDocument& answer, int& code) {
  String payload;
  serializeJson(body, payload);
  code = spoolmanPostJson(base, path, payload, answer, 5000);
}

int uniqueNamed(const JsonDocument& rows, const char* name) {
  int found = 0;
  if (!rows.is<JsonArrayConst>()) return -1;
  for (auto row : rows.as<JsonArrayConst>()) {
    if (strcasecmp(row["name"] | "", name) != 0) continue;
    if (found || (row["id"] | 0) <= 0) return -1;
    found = row["id"].as<int>();
  }
  return found;
}

bool current() { return generation == backendGeneration(); }

bool confirmed(int code, int id, CreateStep step, JsonDocument& out) {
  if (code >= 200 && code < 300 && id > 0) return true;
  if (code == 400 || code == 422) {
    out["message"] = "Spoolman rejected these values.";
    return false;
  }
  uncertain = job;
  awaiting = step;
  out["unconfirmed"] = true;
  return false;
}

void verifyRegistration(int spool, const String& marker, JsonDocument& out, bool allowRepair) {
  out["spool_id"] = spool;
  out["unconfirmed"] = true;
  out["message"] = "Spool saved. Verify or finish the same registration.";
  JsonDocument record(backendJobJsonAllocator());
  const auto read = [&]() {
    record.clear();
    return current() && spoolmanGetSpoolJson(base, spool, record) == 200 &&
           (record["id"] | 0) == spool && !(record["archived"] | true) &&
           marker == (record["comment"] | "");
  };
  if (!read()) return;
  char hex[24];
  tagUidNormalize(job.uid, hex, sizeof(hex));
  const auto linked = [&]() { return cardUidsContain(record["extra"]["card_uids"] | "", hex); };
  const auto weighed = [&]() {
    return job.measured && fabsf((record["remaining_weight"] | -999.0f) - job.remaining) < 0.1f &&
           fabsf((record["initial_weight"] | -999.0f) - job.weight) < 0.1f;
  };
  bool linkOk = linked(), weightOk = weighed();
  out["linked"] = linkOk;
  out["weighed"] = weightOk;
  if (allowRepair && (!linkOk || (job.measured && !weightOk)) &&
      padMatches(job) && uidFree(job.uid, spool) && padMatches(job)) {
    if (!linkOk) {
      const auto list = record["extra"]["card_uids"];
      const char* existing = list | "";
      // Do not replace another identifier or overwrite a changed binding.
      if ((!list.isNull() && !list.is<const char*>()) ||
          (*existing && strcmp(existing, "\"\"") != 0)) return;
      spoolmanPatchExtraField(base, spool, "card_uids", hex);
      if (!read()) return;
      linkOk = linked();
      out["linked"] = linkOk;
    }
    if (linkOk && job.measured && !weightOk && padMatches(job) && current() &&
        editionSpoolPad().weightSpool == spool &&
        fabsf((record["initial_weight"] | -999.0f) - job.weight) < 0.1f) {
      spoolmanPatchSpoolRemaining(base, spool, job.remaining);
      if (!read()) return;
      linkOk = linked();
      weightOk = weighed();
      out["linked"] = linkOk;
      out["weighed"] = weightOk;
    }
  }
  if (!linkOk || (job.measured && !weightOk)) return;
  if (!uidFree(job.uid, spool)) {
    out["linked"] = false;
    out["message"] = "Tag changed, is already linked, or could not be verified.";
    return;
  }
  out["ok"] = true;
  out["unconfirmed"] = false;
  out["message"] = "Spool saved and NFC link verified.";
}

void create(JsonDocument& out) {
  JsonDocument doc(backendJobJsonAllocator()), body(backendJobJsonAllocator());
  out["ok"] = false;
  out["message"] = "Check Spoolman before retrying.";
  int fid = job.filament;
  if (awaiting != CreateStep::None &&
      (strcmp(uncertain.key, job.key) || uncertain.filament != job.filament ||
       strcmp(uncertain.vendor, job.vendor) || strcmp(uncertain.name, job.name) ||
       strcmp(uncertain.material, job.material) || strcmp(uncertain.color, job.color) ||
       uncertain.density != job.density || uncertain.diameter != job.diameter ||
       uncertain.nozzle != job.nozzle || uncertain.bed != job.bed ||
       uncertain.weight != job.weight || uncertain.tare != job.tare || uncertain.remaining != job.remaining ||
       uncertain.measured != job.measured || strcmp(uncertain.uid, job.uid))) {
    out["message"] = "A previous create is unconfirmed. Retry that operation to verify its result.";
    out["unconfirmed"] = true;
    return;
  }
  out["unconfirmed"] = awaiting != CreateStep::None;
  JsonDocument spoolFilter(backendJobJsonAllocator());
  spoolFilter[0]["id"] = spoolFilter[0]["comment"] = spoolFilter[0]["archived"] = true;
  spoolFilter[0]["filament"]["id"] = true;
  const String markerBase = String("FHS operation ") + job.key;
  String marker = markerBase;
  if (job.uid[0]) {
    char hex[24];
    tagUidNormalize(job.uid, hex, sizeof(hex));
    marker += String(" / ") + hex + "/" + String(job.weight, 3) + "/" +
              String(job.tare, 3) + "/" + String(job.remaining, 0);
  }
  int spool = 0;
  constexpr int spoolPage = 50;
  for (int offset = 0; ; offset += spoolPage) {
    const String spoolPath = String("/api/v1/spool?allow_archived=true&sort=id:asc&limit=") + spoolPage + "&offset=" + offset;
    if (!current() || spoolmanGetJson(base, spoolPath.c_str(), doc, 5000, &spoolFilter) != 200 ||
        !doc.is<JsonArrayConst>()) return;
    for (auto row : doc.as<JsonArrayConst>()) {
      const String comment = row["comment"] | "";
      if (comment != marker) {
        if (comment == markerBase || comment.startsWith(markerBase + " / ")) {
          out["message"] = "A previous create is unconfirmed. Retry that operation to verify its result.";
          out["unconfirmed"] = true;
          return;
        }
        continue;
      }
      if (spool || (row["archived"] | false)) return;
      spool = row["id"] | 0;
      if (spool <= 0) return;
      out["filament_id"] = row["filament"]["id"] | 0;
    }
    if (doc.size() < spoolPage) break;
    doc.clear();
  }
  if (spool) {
    awaiting = CreateStep::None;
    if (job.uid[0]) { verifyRegistration(spool, marker, out, true); return; }
    out["unconfirmed"] = false;
    out["spool_id"] = spool;
    out["ok"] = true;
    out["message"] = "Spool already saved.";
    return;
  }
  if (awaiting == CreateStep::Spool) return;
  if (job.uid[0] && (!editionSpoolPad().unknown || !padMatches(job) || !uidFree(job.uid, 0))) {
    out["message"] = "Tag changed, is already linked, or could not be verified.";
    return;
  }
  doc.clear();
  if (!fid) {
    // Fetch the whole relevant set so a duplicate is never created from an
    // incomplete page. Only the fields compared below enter the document.
    JsonDocument filter(backendJobJsonAllocator());
    filter[0]["id"] = filter[0]["name"] = true;
    if (spoolmanGetJson(base, "/api/v1/vendor", doc, 5000, &filter) != 200) return;
    int vendor = uniqueNamed(doc, job.vendor);
    if (vendor < 0 || !current()) return;
    if (awaiting == CreateStep::Vendor && vendor > 0) awaiting = CreateStep::None;
    if (!vendor) {
      if (awaiting != CreateStep::None) return;
      body["name"] = job.vendor;
      doc.clear();
      int code = 0;
      post("/api/v1/vendor", body, doc, code);
      vendor = doc["id"] | 0;
      if (!confirmed(code, vendor, CreateStep::Vendor, out)) return;
    }
    out["vendor_id"] = vendor;
    filter[0]["material"] = filter[0]["density"] = filter[0]["diameter"] = filter[0]["color_hex"] = true;
    filter[0]["weight"] = filter[0]["spool_weight"] = true;
    filter[0]["settings_extruder_temp"] = filter[0]["settings_bed_temp"] = true;
    doc.clear();
    const String path = String("/api/v1/filament?vendor.id=") + vendor;
    if (spoolmanGetJson(base, path.c_str(), doc, 5000, &filter) != 200) return;
    fid = uniqueNamed(doc, job.name);
    if (fid < 0 || !current()) return;
    if (fid) {
      for (auto row : doc.as<JsonArrayConst>()) {
        if ((row["id"] | 0) != fid) continue;
        if (strcasecmp(row["material"] | "", job.material) || strcasecmp(row["color_hex"] | "", job.color) ||
            fabsf((row["density"] | 0.0f) - job.density) > 0.001f ||
            fabsf((row["diameter"] | 0.0f) - job.diameter) > 0.001f ||
            (job.nozzle >= 0 && (row["settings_extruder_temp"] | -1) != job.nozzle) ||
            (job.bed >= 0 && (row["settings_bed_temp"] | -1) != job.bed)) {
          out["message"] = "A filament with this name has different parameters.";
          return;
        }
      }
      if (awaiting == CreateStep::Filament) awaiting = CreateStep::None;
    } else {
      if (awaiting != CreateStep::None) return;
      body.clear();
      body["vendor_id"] = vendor; body["name"] = job.name; body["material"] = job.material;
      body["density"] = job.density; body["diameter"] = job.diameter; body["color_hex"] = job.color;
      body["weight"] = job.weight; body["spool_weight"] = job.tare;
      if (job.nozzle >= 0) body["settings_extruder_temp"] = job.nozzle;
      if (job.bed >= 0) body["settings_bed_temp"] = job.bed;
      doc.clear();
      int code = 0;
      post("/api/v1/filament", body, doc, code);
      fid = doc["id"] | 0;
      if (!confirmed(code, fid, CreateStep::Filament, out)) return;
    }
  } else {
    const String path = String("/api/v1/filament/") + fid;
    if (spoolmanGetJson(base, path.c_str(), doc, 5000) != 200 || (doc["id"] | 0) != fid) return;
  }
  out["filament_id"] = fid;

  if (awaiting != CreateStep::None || !current()) return;
  if (job.uid[0] && (!uidFree(job.uid, 0) || !editionSpoolPad().unknown ||
                     !padMatches(job) || !current())) {
    out["message"] = "Tag or weight changed, or UID could not be verified.";
    return;
  }
  out["unconfirmed"] = false;
  body.clear();
  body["filament_id"] = fid; body["initial_weight"] = job.weight;
  body["remaining_weight"] = job.remaining >= 0 ? job.remaining : job.weight;
  if (job.tare > 0 || job.measured) body["spool_weight"] = job.tare;
  if (job.uid[0]) {
    char hex[24];
    tagUidNormalize(job.uid, hex, sizeof(hex));
    body["extra"]["card_uids"] = String("\"") + hex + "\"";
  }
  body["comment"] = marker;
  doc.clear();
  int code = 0;
  post("/api/v1/spool", body, doc, code);
  spool = doc["id"] | 0;
  if (!confirmed(code, spool, CreateStep::Spool, out)) return;
  if (job.uid[0]) { verifyRegistration(spool, marker, out, false); return; }
  out["spool_id"] = spool;
  out["ok"] = true;
  out["message"] = "Spool saved.";
}

#ifdef SPOOLMANSCALE_GUITION
bool colorCurrent(const ColorReview& data) {
  const auto live = readColorState();
  return current() && wifi_ok && millis() - live.updated <= 1000 &&
      live.measurement == data.target.measurement && live.revision == data.revision &&
      (data.target.source != FilamentColorEdit::Source::Web || data.access == webMaintenanceRevision()) &&
      data.target.valid(editionColorContext());
}

bool readColor(ColorReview& data, JsonDocument& out) {
  JsonDocument doc(backendJobJsonAllocator());
  const int spool = data.target.spool();
  if (!colorCurrent(data)) return false;
  const int code = spoolmanGetSpoolJson(base, spool, doc);
  if (code != 200) {
    if (code <= 0 || code >= 500) out["message"] = "Spoolman unavailable.";
    return false;
  }
  if ((doc["id"] | 0) != spool || (doc["archived"] | true)) return false;
  if (!data.target.inventorySpool &&
      !cardUidsContain(doc["extra"]["card_uids"] | "",data.target.nfc.uid)) return false;
  const auto filament = doc["filament"];
  const int id = filament["id"] | 0;
  if (id <= 0 || (data.filament && id != data.filament) ||
      (!data.target.inventorySpool && id != data.target.nfc.filament)) return false;
  const auto multi = filament["multi_color_hexes"];
  if (!multi.isNull() && (!multi.is<const char*>() || *(multi | ""))) {
    out["message"] = "Multicolor filaments cannot be changed here.";
    return false;
  }
  const char* old = filament["color_hex"] | "";
  if (*old && !FilamentColorEdit::validHex(old)) return false;
  data.filament = id;
  snprintf(data.old,sizeof data.old,"%s",old);
  data.name = filament["name"] | "";
  data.vendor = filament["vendor"]["name"] | "";
  data.material = filament["material"] | "";
  return colorCurrent(data);
}

bool countColorUses(ColorReview& data) {
  JsonDocument doc(backendJobJsonAllocator()), filter(backendJobJsonAllocator());
  filter[0]["id"] = true;
  filter[0]["filament"]["id"] = true;
  data.uses = {};
  int last = 0;
  bool includesSpool = false;
  for (int offset=0; offset<10000; offset+=50) {
    const String path = String("/api/v1/spool?allow_archived=true&sort=id:asc&limit=50&filament.id=")
                      + data.filament + "&offset=" + offset;
    if (!colorCurrent(data) ||
        spoolmanGetJson(base,path.c_str(),doc,5000,&filter) != 200 || !doc.is<JsonArrayConst>()) return false;
    for (auto spool : doc.as<JsonArrayConst>()) {
      const int id = spool["id"] | 0;
      if (id <= last || (spool["filament"]["id"] | 0) != data.filament) return false;
      includesSpool |= id == data.target.spool();
      data.uses.add(id);
      last = id;
    }
    if (doc.size() < 50) return includesSpool;
    doc.clear();
  }
  return false;
}

void runColor(JsonDocument& out) {
  const bool update = job.action == EditionSpoolAction::UpdateColor;
  out["ok"] = false;
  out["message"] = "Could not verify the spool or filament. Review again.";
  if (update && (!colorToken || colorToken != review.token)) return;
  const ColorReview previous = review;
  review.token = 0;
  if (update && (previous.gen != generation || !previous.target.matches(colorTarget) ||
      strcmp(previous.next,job.color) || previous.revision != colorRevision ||
      previous.access != colorAccess || int32_t(millis()-previous.expires) >= 0)) return;
  ColorReview data;
  data.target = colorTarget;
  data.revision = colorRevision;
  data.access = colorAccess;
  memcpy(data.next, job.color, sizeof data.next);
  if (update) data.filament = previous.filament;
  if (!readColor(data,out) ||
      (!data.target.inventorySpool && !uidFree(data.target.nfc.uid,data.target.spool())) ||
      !countColorUses(data) || !readColor(data,out)) return;
  if (!update) {
    data.expires = millis() + 120000;
    data.gen = generation;
    data.token = esp_random();
    if (!data.token) data.token = 1;
    review = data;
    out["token"] = data.token;
    out["name"] = data.name;
    out["vendor"] = data.vendor;
    out["material"] = data.material;
    out["old"] = data.old;
    out["next"] = data.next;
    out["spool"] = data.target.spool();
    out["count"] = data.uses.count;
    out["ok"] = true;
    return;
  }
  using FilamentColorEdit::Outcome;
  // Only confirmed metadata is patched. The Spoolman API has no compare-and-swap.
  switch (FilamentColorEdit::writeVerified([&]() {
    return data.uses.matches(previous.uses) && !strcasecmp(data.old,previous.old) &&
      data.name == previous.name && data.vendor == previous.vendor && data.material == previous.material &&
      colorCurrent(data) &&
      int32_t(millis()-previous.expires) < 0;
  }, [&]() {
    return spoolmanPatchFilamentColor(base,data.filament,job.color);
  }, [&]() {
    JsonDocument reply(backendJobJsonAllocator());
    const String path = String("/api/v1/filament/") + data.filament;
    return current() && spoolmanGetJson(base,path.c_str(),reply,5000) == 200 &&
           (reply["id"] | 0) == data.filament &&
           !strcasecmp(reply["color_hex"] | "",job.color);
  })) {
    case Outcome::Changed: return;
    case Outcome::Rejected: out["message"] = "Spoolman rejected the color update."; return;
    case Outcome::Unconfirmed: out["message"] = "Color update could not be verified. Check Spoolman."; return;
    case Outcome::Verified:
      out["ok"] = true;
      out["filament"] = data.filament;
      out["message"] = "Filament color updated";
  }
}

void listColorSpools(JsonDocument& out) {
  JsonDocument rows(backendJobJsonAllocator()), filter(backendJobJsonAllocator());
  const int selected = job.filament; // An exact spool ID filter uses the individual endpoint.
  int code;
  if (selected) {
    code = spoolmanGetSpoolJson(base, selected, rows);
  } else {
    filter[0]["id"] = filter[0]["archived"] = true;
    auto filament = filter[0]["filament"];
    filament["id"] = filament["name"] = filament["material"] = filament["color_hex"] = true;
    filament["vendor"]["name"] = true;
    String path = String("/api/v1/spool?allow_archived=false&sort=id:asc&limit=") +
        (editionColorPageSize + 1) + "&offset=" + job.offset;
    if (job.name[0]) path += String("&filament.name=") + spoolmanUrlEncode(job.name);
    code = spoolmanGetJson(base,path.c_str(),rows,5000,&filter);
  }
  if (!current() || (code != 200 && !(selected && code == 404)) ||
      (!selected && !rows.is<JsonArrayConst>())) {
    out["ok"] = false;
    out["message"] = "Spoolman unavailable.";
    return;
  }
  auto entries = out["spools"].to<JsonArray>();
  const auto append = [&entries](JsonVariantConst row) {
    const auto filament = row["filament"];
    if ((row["id"] | 0) <= 0 || (row["archived"] | true) || (filament["id"] | 0) <= 0) return;
    auto entry = entries.add<JsonObject>();
    entry["id"] = row["id"];
    entry["name"] = filament["name"];
    entry["material"] = filament["material"];
    entry["vendor"] = filament["vendor"]["name"];
    entry["color"] = filament["color_hex"];
  };
  if (selected && (rows["id"] | 0) == selected) append(rows.as<JsonVariantConst>());
  if (!selected) {
    unsigned seen = 0;
    for (auto row : rows.as<JsonArrayConst>()) {
      if (seen++ >= editionColorPageSize) break;
      append(row);
    }
  }
  out["more"] = !selected && rows.size() > editionColorPageSize;
  out["ok"] = true;
}
#endif

void run(JsonDocument& out, BackendListResult& result) {
  if (job.action == EditionSpoolAction::Create) { create(out); return; }
#ifdef SPOOLMANSCALE_GUITION
  if (job.action == EditionSpoolAction::ColorInventory) { listColorSpools(out); return; }
  if (job.action == EditionSpoolAction::InspectColor || job.action == EditionSpoolAction::UpdateColor) {
    runColor(out);
    return;
  }
#endif
  JsonDocument rows(backendJobJsonAllocator()), filter(backendJobJsonAllocator());
  if (job.action == EditionSpoolAction::Vendors) {
    filter[0]["name"] = true;
    result.code = spoolmanGetJson(base, "/api/v1/vendor?sort=name:asc", rows, 5000, &filter);
    const bool ok = result.code == 200 && rows.is<JsonArrayConst>();
    out["ok"] = ok;
    if (!ok) { out["message"] = "Manufacturer list unavailable."; return; }
    auto names = out["vendors"].to<JsonArray>();
    for (auto row : rows.as<JsonArrayConst>()) {
      const char* name = row["name"] | "";
      if (*name && strlen(name) < sizeof(job.vendor)) names.add(name);
    }
    return;
  }
  filter[0]["id"] = filter[0]["name"] = filter[0]["weight"] = filter[0]["spool_weight"] = true;
  filter[0]["color_hex"] = true;
  filter[0]["vendor"]["name"] = true;
  const String path = String("/api/v1/filament?sort=id:asc&limit=") + (pageSize + 1) + "&offset=" + job.offset;
  result.code = spoolmanGetJson(base, path.c_str(), rows, 5000, &filter);
  const bool ok = result.code == 200 && rows.is<JsonArrayConst>();
  out["ok"] = ok;
  if (!ok) { out["message"] = "Filament list unavailable."; return; }
  auto entries = out["filaments"].to<JsonArray>();
  for (auto row : rows.as<JsonArrayConst>()) {
    if (entries.size() == pageSize) break;
    entries.add(row);
  }
  out["more"] = rows.size() > pageSize;
}
} // namespace

EditionSpoolPad editionSpoolPad() {
  portENTER_CRITICAL(&padMux);
  const auto snapshot = pad;
  portEXIT_CRITICAL(&padMux);
  return snapshot;
}

void editionInvalidateSpoolPad() {
  portENTER_CRITICAL(&padMux);
  if (pad.uid[0]) ++pad.placement;
  pad.uid[0] = '\0';
  pad.unknown = pad.stable = false;
  pad.weightSpool = 0;
  portEXIT_CRITICAL(&padMux);
}

void editionPublishSpoolPad(bool stable) {
  auto next = editionSpoolPad();
  const bool present = currentScaleTag() && backendMode() == BACKEND_SPOOLMAN &&
                       tagFieldEffective() == TAG_FIELD_CARD_UIDS;
  const char* uid = present ? g_tag.uid_str : "";
  if (strcmp(next.uid, uid)) {
    next.placement = next.placement ? next.placement + 1 : esp_random();
    if (!next.placement) next.placement = 1;
    next.placedAt = millis();
  }
  snprintf(next.uid, sizeof(next.uid), "%s", uid);
  next.unknown = *uid && !sm_found && !lookupPending() && lookupUnknownIsCertain();
  next.calibrated = scaleHasCalibratedReading();
  next.stable = next.calibrated && stable && millis() - next.placedAt >= 1200;
  next.weightSpool = scaleCanWriteSpool(sm_id) ? sm_id : 0;
  const bool identified = *uid && sm_found && !sm_archived && sm_dup_count <= 1 && !lookupPending() &&
                          cardUidsContain(sm_tag_values[TAG_FIELD_CARD_UIDS],uid);
  next.spool = identified ? sm_id : 0;
  next.filament = identified ? sm_filament_id : 0;
  next.gross = next.calibrated ? scale_weight_g : 0;
  next.updated = millis();
  portENTER_CRITICAL(&padMux);
  pad = next;
  portEXIT_CRITICAL(&padMux);
#ifdef SPOOLMANSCALE_GUITION
  publishColorState();
#endif
}

bool editionReadSpoolRequest(JsonObjectConst json, EditionSpoolRequest& request) {
  request.filament = json["filament_id"] | 0;
  request.weight = json["weight"] | 0.0f;
  request.tare = json["tare"] | -1.0f;
  if (!between(request.weight, 1, 30000) || !between(request.tare, 0, 30000) ||
      request.filament < 0 || !field(json, "key", request.key)) return false;
  for (const char* p = request.key; *p; ++p) if (!isalnum((unsigned char)*p) && *p != '-') return false;
  if (!json["uid"].isNull()) {
    if (!field(json, "uid", request.uid)) return false;
    char hex[24];
    tagUidNormalize(request.uid, hex, sizeof(hex));
    if (strlen(hex) != 8 && strlen(hex) != 14) return false;
    request.placement = json["placement"] | 0u;
    request.measured = json["measured"] | false;
    if (!request.placement) return false;
    if (request.measured) {
      request.gross = json["gross"] | -1.0f;
      if (!between(request.gross, request.tare, 60000) ||
          request.gross - request.tare > request.weight) return false;
      request.remaining = roundf(request.gross - request.tare);
      if (request.remaining > request.weight) return false;
    }
  } else if (json["measured"] | false) return false;
  if (request.filament > 0) return true;
  const auto temperature = [json](const char* key, int max, int& value) {
    const auto field = json[key];
    value = -1;
    if (field.isNull()) return true;
    if (!field.is<int>()) return false;
    value = field.as<int>();
    return value >= 0 && value <= max;
  };
  if (!temperature("nozzle", 500, request.nozzle) || !temperature("bed", 200, request.bed)) return false;
  request.diameter = json["diameter"] | 0.0f;
  request.density = json["density"] | 0.0f;
  if (!between(request.diameter, 0.5f, 5) || !between(request.density, 0.1f, 10) ||
      !field(json, "vendor", request.vendor) || !field(json, "name", request.name) ||
      !field(json, "material", request.material) || !field(json, "color", request.color) || strlen(request.color) != 6) return false;
  for (const char* p = request.color; *p; ++p) if (!isxdigit((unsigned char)*p)) return false;
  return true;
}

uint32_t editionStartSpoolJob(const EditionSpoolRequest& request) {
  if (!wifi_ok || pending || backendJobState() != BJS_IDLE || !backendIsConfigured()) return 0;
  snprintf(base, sizeof(base), "%s", backendBaseUrl());
  generation = backendGeneration();
  job = request;
  if (!backendJobStartRead(base, run)) return 0;
  pending = ++serial;
  return pending;
}

#ifdef SPOOLMANSCALE_GUITION
FilamentColorEdit::Context editionColorContext() {
  const auto seen = editionSpoolPad();
  FilamentColorEdit::Context out;
  if (millis() - seen.updated <= 1000 && seen.uid[0]) {
    out.placement = seen.placement;
    out.spool = seen.spool;
    out.filament = seen.filament;
    memcpy(out.uid,seen.uid,sizeof out.uid);
  }
  return out;
}
const char* editionColorBackendBlock() {
  if (!wifi_ok || !sm_reachable || backendMode() != BACKEND_SPOOLMAN || !backendIsConfigured())
    return "Spoolman unavailable.";
  if (pending || backendJobState() != BJS_IDLE) return "Spoolman busy. Try again.";
  return nullptr;
}

uint32_t editionListColorSpools(uint32_t offset, int spool, const char* name) {
  if (editionColorBackendBlock() || otaWebUploadActive() || spool < 0) return 0;
  EditionSpoolRequest request;
  request.action = EditionSpoolAction::ColorInventory;
  request.offset = offset;
  request.filament = spool;
  if (strlen(name) >= sizeof request.name) return 0;
  snprintf(request.name,sizeof request.name,"%s",name);
  return editionStartSpoolJob(request);
}

static uint32_t startColorJob(const FilamentColorEdit::Target& target, uint32_t token, const char* hex) {
  if (editionColorBackendBlock() || !target.valid(editionColorContext()) || !FilamentColorEdit::validHex(hex) ||
      (target.source == FilamentColorEdit::Source::Web && !webGateOpen(GATE_MAINT))) return 0;
  publishColorState();
  const auto state = readColorState();
  if (state.measurement != target.measurement) return 0;
  EditionSpoolRequest request;
  request.action = token ? EditionSpoolAction::UpdateColor : EditionSpoolAction::InspectColor;
  for (unsigned i=0; i<6; ++i) request.color[i] = toupper(static_cast<unsigned char>(hex[i]));
  colorTarget = target;
  colorToken = token;
  colorRevision = state.revision;
  colorAccess = target.source == FilamentColorEdit::Source::Web ? webMaintenanceRevision() : 0;
  return editionStartSpoolJob(request);
}
uint32_t editionInspectColor(const FilamentColorEdit::Target& target, const char* hex) {
  return startColorJob(target,0,hex);
}
uint32_t editionUpdateColor(const FilamentColorEdit::Target& target, uint32_t token, const char* hex) {
  return token ? startColorJob(target,token,hex) : 0;
}
#endif

void editionSpoolTick() {
  if (!pending || backendJobState() != BJS_DONE) return;
  const bool sameBackend = current();
#ifdef FHS_AUDIO_GUITION
  if (job.action == EditionSpoolAction::Create) {
    const auto& result = backendJobDoc();
    Audio::result(sameBackend && (result["ok"] | false) && (result["spool_id"] | 0) > 0);
  }
#endif
  auto* answerSlot = job.action == EditionSpoolAction::Create ? &createAnswer : &optionsAnswer;
#ifdef SPOOLMANSCALE_GUITION
  const bool colorJob = job.action == EditionSpoolAction::InspectColor || job.action == EditionSpoolAction::UpdateColor;
  if (colorJob) answerSlot = &colorAnswer;
  if (job.action == EditionSpoolAction::ColorInventory) answerSlot = &colorListAnswer;
  const bool refreshColor = sameBackend && job.action == EditionSpoolAction::UpdateColor && (backendJobDoc()["ok"] | false);
  const int changedFilament = refreshColor ? (backendJobDoc()["filament"] | 0) : 0;
#endif
  auto& answer = *answerSlot;
  const bool refreshTag = sameBackend && job.uid[0] && (backendJobDoc()["linked"] | false);
  answer.json = "";
  if (sameBackend) serializeJson(backendJobDoc(), answer.json);
  else answer.json = "{\"ok\":false,\"unconfirmed\":true,\"message\":\"Spoolman changed. Check the previous server before retrying.\"}";
  answer.id = pending;
  pending = 0;
  backendJobTake();
#ifdef SPOOLMANSCALE_GUITION
  if (refreshColor) {
    spoolCacheForget("filament color");
    const auto live = editionColorContext();
    if (live.matches(live) && live.filament == changedFilament) querySpoolman(live.uid, LOOKUP_FROM_UID);
  }
#endif
  if (refreshTag) {
    spoolCacheForget("web NFC registration");
    if (currentScaleTag() && strcmp(job.uid, g_tag.uid_str) == 0) {
      querySpoolman(job.uid, LOOKUP_FROM_UID);
      if (!lookupPending()) lookupFollowUp(LOOKUP_FROM_UID, job.uid);
    }
  }
}

const char* editionSpoolResult(uint32_t id) {
#ifdef SPOOLMANSCALE_GUITION
  if (id && id == colorAnswer.id) return colorAnswer.json.c_str();
  if (id && id == colorListAnswer.id) return colorListAnswer.json.c_str();
#endif
  if (id && id == createAnswer.id) return createAnswer.json.c_str();
  if (id && id == optionsAnswer.id) return optionsAnswer.json.c_str();
  return nullptr;
}
#endif
