#include "../src/services/u1_assign.h"
#include "../src/services/backend_job_policy.h"
#include "../src/services/nfc_lookup_guard.h"
#include "../src/services/u1_rfid.h"

#include <assert.h>
#include <initializer_list>
#include <stdio.h>

using namespace U1;

namespace {

constexpr uint32_t now = 8000;
constexpr int target = 2;
constexpr int selected = 3;

Snapshot standby() {
  Snapshot s;
  s.hasData = s.idle = s.sdIdle = s.notPaused = s.afcAgrees = true;
  s.printer = s.inventory = Link::Online;
  s.updatedAt = now;
  snprintf(s.klippy, sizeof(s.klippy), "ready");
  snprintf(s.state, sizeof(s.state), "standby");
  const int spools[]{7, 2, 5, 6};
  const int tools[]{2, 0, 3, 1};
  for (int e = 0; e < channelCount; ++e) {
    s.channel[e].spoolId = s.channel[e].afcId = spools[e];
    s.mapping[e] = tools[e];
  }
  s.mappingComplete = mapTools(s.mapping, s.channel);
  return s;
}

void checkGates() {
  const AssignGate ready{true, true, true, true, true, true};
  const auto before = standby();
  const auto allowed = [](const AssignGate& gate, const Snapshot& s, int channel, int id) {
    return allowAssign(gate, s, now, channel, id);
  };
  assert(allowed(ready, before, target, selected));
  assert(before.channel[target].logicalMask == 1);
  for (const auto member : {&AssignGate::enabled, &AssignGate::assignIdle, &AssignGate::online,
                            &AssignGate::currentTag, &AssignGate::checkedTagAndMode,
                            &AssignGate::reconciled}) {
    auto blocked = ready;
    blocked.*member = false;
    assert(!allowed(blocked, before, target, selected));
  }
  for (const auto member : {&Snapshot::hasData, &Snapshot::mappingComplete, &Snapshot::afcAgrees}) {
    auto blocked = before;
    blocked.*member = false;
    assert(!allowed(ready, blocked, target, selected));
  }
  for (const char* state : {"printing", "paused", "complete", "cancelled"}) {
    auto active = before;
    active.idle = active.sdIdle = active.notPaused = false;
    snprintf(active.state, sizeof(active.state), "%s", state);
    assert(allowed(ready, active, target, selected));
  }
  for (const char* state : {"error", ""}) {
    auto blocked = before;
    snprintf(blocked.state, sizeof(blocked.state), "%s", state);
    assert(!allowed(ready, blocked, target, selected));
  }
  auto blocked = before;
  snprintf(blocked.klippy, sizeof(blocked.klippy), "shutdown");
  assert(!allowed(ready, blocked, target, selected));
  blocked = before;
  blocked.updatedAt -= assignFreshMs + 1;
  assert(!allowed(ready, blocked, target, selected));
  assert(!allowed(ready, before, -1, selected));
  assert(!allowed(ready, before, channelCount, selected));
  assert(!allowed(ready, before, target, 0));
  assert(!allowed(ready, before, target, 7));
  assert(!allowed(ready, before, target, 5));
}

void checkBackgroundRefresh() {
  const CandidateKey first{1, 12, selected};
  const CandidateKey second{1, 13, 1};
  const CandidateKey reconnected{2, 14, selected};
  TagProof published;
  assert(published.refreshDue(first, now));
  assert(!published.valid(first, now));
  assert(published.accept({first, {true, true, now}}, first));

  TimedCheck spoolLink{true, true, now};
  auto printer = standby();
  const auto ready = [&](const CandidateKey& tag, uint32_t at, bool present, bool assigning,
                         bool external) {
    const AssignGate gate{true, !assigning, onlineForAssign(printer), present,
                          published.valid(tag, at) && spoolLink.valid(at) && external, true};
    return allowAssign(gate, printer, at, target, tag.spoolId);
  };

  assert(ready(first, now, true, false, true));
  // Starting a normal poll or refreshing the tag proof leaves the last completed
  // checks in place while their clocks are valid. Only a real assignment locks them.
  const auto refreshAt = now + proofRefreshMs;
  printer.updatedAt = refreshAt;
  assert(published.refreshDue(first, refreshAt) && spoolLink.refreshDue(refreshAt));
  assert(!published.accept({first, {}}, first));
  assert(ready(first, refreshAt, true, false, true));
  assert(!ready(first, refreshAt, true, true, true));
  assert(!ready(first, refreshAt, false, false, true));
  assert(!ready(first, refreshAt, true, false, false));

  printer.printer = Link::Offline;
  assert(!ready(first, refreshAt, true, false, true));
  printer.printer = Link::Online;
  printer.inventory = Link::Offline;
  assert(!ready(first, refreshAt, true, false, true));
  printer.inventory = Link::Online;
  snprintf(printer.state, sizeof(printer.state), "printing");
  assert(ready(first, refreshAt, true, false, true));
  snprintf(printer.state, sizeof(printer.state), "standby");

  assert(!ready(second, refreshAt, true, false, true));
  assert(!published.accept({first, {true, true, refreshAt}}, second));
  assert(!published.accept({first, {true, true, refreshAt}}, reconnected));
  assert(published.accept({second, {true, true, refreshAt}}, second));
  assert(ready(second, refreshAt, true, false, true));
  // A late verdict for the previous tag cannot clobber the current one.
  assert(!published.accept({first, {true, false, refreshAt + 1}}, second));
  assert(ready(second, refreshAt, true, false, true));
  assert(!ready(second, refreshAt + assignFreshMs + 1, true, false, true));
  printer.updatedAt = now + proofMs + 1;
  assert(!ready(second, printer.updatedAt, true, false, true)); // SpoolLink expired
  spoolLink = {true, true, printer.updatedAt};
  assert(ready(second, printer.updatedAt, true, false, true));
  printer.updatedAt = refreshAt + proofMs + 1;
  spoolLink = {true, true, printer.updatedAt};
  assert(!ready(second, printer.updatedAt, true, false, true)); // UID proof expired
  assert(published.accept({second, {true, false, printer.updatedAt}}, second));
  assert(!ready(second, printer.updatedAt, true, false, true));
}

void checkInventory() {
  InventoryProof proof{9, selected};
  assert(!proof.unique());
  assert(proof.complete(9));
  assert(!proof.complete(8));
  assert(!proof.complete(10));
  assert(proof.match(true, true, selected));
  assert(proof.unique());
  assert(!proof.match(true, false, 5));  // archived records count toward ambiguity
  assert(!proof.unique());
  assert(!(InventoryProof{1001, selected}.complete(1001)));
  assert(!(InventoryProof{9, selected}.match(false, true, selected)));
  assert(!(InventoryProof{9, selected}.match(true, false, selected)));
  assert(!(InventoryProof{9, selected}.match(true, true, 5)));
}

void checkUid() {
  AssignUid uid;
  assert(decodeTag("04:ab:00:12:34:56:Ff", AssignTagKind::Ntag, uid));
  constexpr uint8_t expected[]{4, 171, 0, 18, 52, 86, 255};
  assert(uid.length == sizeof(expected) && memcmp(uid.bytes, expected, uid.length) == 0);
  assert(strcmp(uid.hex, "04AB00123456FF") == 0);
  assert(decodeTag("00:ab:00:Ff", AssignTagKind::Snapmaker, uid));
  constexpr uint8_t snapmaker[]{0, 171, 0, 255};
  assert(uid.length == sizeof(snapmaker) && memcmp(uid.bytes, snapmaker, uid.length) == 0);
  assert(strcmp(uid.hex, "00AB00FF") == 0);
  assert(!decodeTag("04:AB:00:12", AssignTagKind::Ntag, uid));
  assert(!decodeTag("04:AB:00:12", AssignTagKind::None, uid));
  assert(!decodeTag("04:AB:00:12:34:56:FF", AssignTagKind::Snapmaker, uid));
  assert(!decodeTag("04:AB:00:1N:34:56:FF", AssignTagKind::Ntag, uid));
  assert(!decodeTag("00:00:00:00:00:00:00", AssignTagKind::Ntag, uid));
  assert(!decodeTag("00:00:00:00", AssignTagKind::Snapmaker, uid));
  assert(uid.length == 0);
  assert(strcmp(detectPath, "/printer/filament_detect/set") == 0);
}

void checkDispatch() {
  auto initial = standby();
  auto zero = initial, assigned = initial, conflict = initial, remapped = initial;
  zero.channel[target].spoolId = zero.channel[target].afcId = 0;
  assigned.channel[target].spoolId = assigned.channel[target].afcId = selected;
  conflict.channel[1].spoolId = conflict.channel[1].afcId = 10;
  remapped.mapping[0] = 0;
  remapped.mapping[1] = 2;
  remapped.mappingComplete = mapTools(remapped.mapping, remapped.channel);

  const auto scenario = [&](int response, std::initializer_list<Snapshot> samples, Outcome wanted) {
    auto cursor = samples.begin();
    int attempts = 0, postCode = 0;
    Snapshot latest = initial;
    const auto result = dispatchOnce(initial, latest, target, selected, postCode,
        [&]() { ++attempts; return response; },
        [&](Snapshot& s) {
          if (cursor == samples.end()) return false;
          s = *cursor++;
          return true;
        });
    assert(attempts == 1);
    assert(postCode == response);
    assert(result == wanted);
    if (result == Outcome::Verified) assert(latest.channel[target].spoolId == selected);
    if (result == Outcome::NotSent) assert(cursor == samples.begin());
  };

  scenario(200, {zero, assigned}, Outcome::Verified);
  scenario(200, {initial, zero}, Outcome::Unknown);
  scenario(200, {}, Outcome::Unknown);
  scenario(-11, {assigned}, Outcome::Unknown);
  scenario(200, {zero, conflict}, Outcome::Conflict);
  scenario(200, {remapped}, Outcome::Conflict);
  scenario(0, {assigned}, Outcome::NotSent);
  auto afcPending = assigned;
  afcPending.channel[target].afcId = 0;
  scenario(200, {afcPending, assigned}, Outcome::Verified);
}

void checkNfcPublication() {
  const char* a = "04:A1:11:22:33:44:55";
  const char* b = "04:B2:11:22:33:44:55";
  assert(nfcLookupCurrent(4, 4, 2, 2, true, false, true, a, a));
  assert(!nfcLookupCurrent(4, 5, 2, 2, true, false, true, a, a));
  assert(!nfcLookupCurrent(4, 4, 2, 2, true, false, true, a, b));
  assert(!nfcLookupCurrent(4, 4, 2, 2, true, false, false, a, a));
  assert(!nfcLookupCurrent(4, 4, 2, 3, true, false, true, a, a));
  assert(!nfcLookupCurrent(4, 4, 2, 2, false, false, true, a, a));
  assert(nfcLookupCurrent(4, 4, 2, 2, true, true, false, "", ""));
}

void checkStandalone() {
  const char* uid = "04:A1:11:22:33:44:55";
  const auto nfc = [&] { return nfcLookupCurrent(4, 4, 2, 2, true, false, true, uid, uid); };
  auto printer = standby();
  const auto canAssign = [&](bool enabled) {
    const AssignGate gate{enabled, true, onlineForAssign(printer), nfc(), true, true};
    return allowAssign(gate, printer, now, target, selected);
  };
  assert(nfc() && canAssign(true));
  printer.printer = Link::Offline;
  assert(nfc() && !canAssign(true));
  assert(nfc() && !canAssign(false));
  printer = standby();
  assert(nfc() && !canAssign(false));
  assert(nfc() && canAssign(true));
}

void checkRfidFaults() {
  using namespace U1;
  assert(rfidReadFault(200) == RfidFault::None);
  assert(rfidReadFault(rfidHeaderTimeout) == RfidFault::Timeout);
  assert(rfidReadFault(rfidBodyTimeout) == RfidFault::Timeout);
  assert(rfidReadFault(503) == RfidFault::Http);
  assert(rfidReadFault(rfidBodyInterrupted) == RfidFault::Transport);
  assert(rfidReadFault(-202) == RfidFault::Parse);
  for (int code : {rfidHeaderTimeout, rfidBodyTimeout, rfidBodyInterrupted, 503, 429})
    assert(retryKlipperRead(code));
  for (int code : {200, 401, 404, -202}) assert(!retryKlipperRead(code));
  assert(!klipperRetryDue(true, 2199, 800, 1000, 45000));
  assert(klipperRetryDue(true, 2200, 800, 1000, 45000));
  assert(!klipperRetryDue(false, 2200, 800, 1000, 45000));
  assert(!klipperRetryDue(true, 45800, 800, 1000, 45000));
}

void checkBackendAdmission() {
  constexpr uint32_t kib = 1024;
  for (uint32_t available = 48000; available <= 54000; available += 250) {
    BackendMemory memory{available, 30000, 7900000, 7800000, true};
    assert(backendMemoryFits(memory, BackendWork::Lookup, false));
    assert(backendMemoryFits(memory, BackendWork::Inventory, false));
    assert(backendMemoryFits(memory, BackendWork::Lookup, true));
    assert(backendMemoryFits(memory, BackendWork::Inventory, true) == (available >= 48 * kib));
    memory.internalFree -= 16 * kib;
    assert(backendMemoryFits(memory, BackendWork::Lookup, false));
  }
  BackendMemory fragmented{54000, 8 * kib - 1, 7900000, 7800000, true};
  assert(!backendMemoryFits(fragmented, BackendWork::Lookup, false));
  ++fragmented.internalLargest;
  assert(backendMemoryFits(fragmented, BackendWork::Lookup, false));
  assert(!backendMemoryFits(fragmented, BackendWork::Lookup, true));
  assert(!backendMemoryFits(fragmented, BackendWork::Inventory, false));
  BackendMemory fragmentedPsram{54000, 30000, 7900000, 64 * kib - 1, true};
  assert(backendMemoryFits(fragmentedPsram, BackendWork::Lookup, false));
  assert(!backendMemoryFits(fragmentedPsram, BackendWork::Inventory, false));
  BackendMemory noPsram{54000, 14000, 0, 0, false};
  assert(backendMemoryFits(noPsram, BackendWork::Lookup, false));
  assert(!backendMemoryFits(noPsram, BackendWork::Inventory, false));
  assert(!backendElapsed(1249, 1000, backendRetryMs));
  assert(backendElapsed(1250, 1000, backendRetryMs));
  assert(!backendElapsed(5999, 1000, backendLogIntervalMs));
  assert(backendElapsed(6000, 1000, backendLogIntervalMs));
  assert(backendElapsed(149, UINT32_MAX - 100, backendRetryMs));
}

} // namespace

int main() {
  checkGates();
  checkBackgroundRefresh();
  checkInventory();
  checkUid();
  checkDispatch();
  checkNfcPublication();
  checkStandalone();
  checkRfidFaults();
  checkBackendAdmission();
  puts("PASS: backend memory and timing, tag publication, RFID faults, expiry, link loss and one-shot assignment");
}
