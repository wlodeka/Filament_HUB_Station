#pragma once

#include <string.h>

#include "u1_model.h"

namespace U1 {

constexpr uint32_t assignFreshMs = 4000;
constexpr uint32_t proofMs = 12000;
constexpr uint32_t proofRefreshMs = 8000;
constexpr uint32_t verifyAssignMs = 8000;
constexpr size_t maxAssignUidBytes = 7;
constexpr char detectPath[] = "/printer/filament_detect/set";

inline bool readyForAssign(const Snapshot& s, uint32_t now) {
  return s.hasData && now - s.updatedAt <= assignFreshMs &&
         strcmp(s.klippy, "ready") == 0 && strcmp(s.state, "standby") == 0 &&
         s.idle && s.sdIdle && s.notPaused && s.mappingComplete && s.afcAgrees;
}

inline bool canUseChannel(const Snapshot& s, int channel, int id) {
  if (channel < 0 || channel >= channelCount || id <= 0) return false;
  for (const auto& entry : s.channel) {
    if (entry.spoolId < 0 || entry.spoolId == id) return false;
  }
  return true;
}

inline bool sameMapping(const Snapshot& before, const Snapshot& after) {
  return after.mappingComplete &&
         memcmp(before.mapping, after.mapping, sizeof(before.mapping)) == 0;
}

inline bool sameChannel(const Channel& before, const Channel& after) {
  return before.spoolId == after.spoolId && before.afcId == after.afcId;
}

struct AssignGate {
  bool enabled;
  bool assignIdle;
  bool online;
  bool currentTag;
  bool checkedTagAndMode;
  bool reconciled;
};

struct TimedCheck {
  bool completed = false;
  bool ok = false;
  uint32_t checkedAt = 0;

  bool valid(uint32_t now) const {
    return completed && ok && now - checkedAt <= proofMs;
  }

  bool refreshDue(uint32_t now) const {
    return !completed || now - checkedAt >= (ok ? proofRefreshMs : 4500);
  }
};

struct CandidateKey {
  uint32_t generation;
  uint32_t epoch;
  int spoolId;

  bool operator==(const CandidateKey& other) const {
    return generation == other.generation && epoch == other.epoch && spoolId == other.spoolId;
  }
};

struct TagProof {
  CandidateKey candidate{};
  TimedCheck check{};

  bool accept(const TagProof& reply, const CandidateKey& current) {
    if (!reply.check.completed || current.spoolId <= 0 || !(current == reply.candidate)) return false;
    *this = reply;
    return true;
  }

  bool valid(const CandidateKey& current, uint32_t now) const {
    return current == candidate && check.valid(now);
  }

  bool refreshDue(const CandidateKey& current, uint32_t now) const {
    return !(current == candidate) || check.refreshDue(now);
  }
};

inline bool onlineForAssign(const Snapshot& s) {
  return s.printer == Link::Online && s.inventory == Link::Online;
}

struct InventoryProof {
  int total;
  int expected;
  int matchCount = 0;

  bool complete(size_t records) const {
    return total > 0 && total <= 1000 && records == static_cast<size_t>(total);
  }

  bool match(bool exact, bool active, int id) {
    return ++matchCount == 1 && exact && active && id == expected;
  }

  bool unique() const { return matchCount == 1; }
};

inline bool allowAssign(const AssignGate& gate, const Snapshot& printer, uint32_t now,
                        int channel, int id) {
  return gate.enabled && gate.assignIdle && gate.online && gate.currentTag &&
         gate.checkedTagAndMode && gate.reconciled && readyForAssign(printer, now) &&
         canUseChannel(printer, channel, id);
}

enum class Observation { Pending, Confirmed, Conflict };
enum class Outcome : uint8_t { None, NotSent, Verified, Conflict, Unknown };

inline Observation observeAssign(const Snapshot& before, const Snapshot& after,
                                 int channel, int id) {
  if (!sameMapping(before, after)) return Observation::Conflict;
  for (int e = 0; e < channelCount; ++e) {
    if (e != channel && !sameChannel(before.channel[e], after.channel[e]))
      return Observation::Conflict;
  }
  const auto& target = after.channel[channel];
  if (target.spoolId == id)
    return target.afcId == id ? Observation::Confirmed : Observation::Pending;
  if (target.spoolId == 0 || target.spoolId == before.channel[channel].spoolId)
    return Observation::Pending;
  return Observation::Conflict;
}

// The transport supplies a single send and a deadline-bounded stream of reads.
// An uncertain acknowledgement can never authorize another send.
template <class Send, class NextRead>
Outcome dispatchOnce(const Snapshot& before, Snapshot& latest, int channel, int id,
                     int& postCode, Send send, NextRead nextRead) {
  postCode = send();
  if (!postCode) return Outcome::NotSent;
  const bool accepted = postCode >= 200 && postCode < 300;
  Snapshot observation;
  while (nextRead(observation)) {
    latest = observation;
    const auto result = observeAssign(before, latest, channel, id);
    if (result == Observation::Conflict) return Outcome::Conflict;
    if (result == Observation::Confirmed && accepted) return Outcome::Verified;
  }
  return Outcome::Unknown;
}

inline int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

struct AssignUid {
  uint8_t bytes[maxAssignUidBytes]{};
  char hex[maxAssignUidBytes * 2 + 1]{};
  size_t length = 0;
};

// Keep the bytes in PN532 scan order. The plain hex form is for SpoolLink.
inline bool decodeTag(const char* input, AssignTagKind kind, AssignUid& output) {
  const size_t length = kind == AssignTagKind::Ntag ? 7 : kind == AssignTagKind::Snapmaker ? 4 : 0;
  output.length = 0;
  if (!input || !length || strlen(input) != length * 3 - 1) return false;
  constexpr char digits[] = "0123456789ABCDEF";
  uint8_t nonzero = 0;
  for (size_t i = 0; i < length; ++i) {
    const int high = hexNibble(input[i * 3]), low = hexNibble(input[i * 3 + 1]);
    if (high < 0 || low < 0 || (i + 1 < length && input[i * 3 + 2] != ':')) return false;
    output.bytes[i] = static_cast<uint8_t>((high << 4) | low);
    nonzero |= output.bytes[i];
    output.hex[i * 2] = digits[high];
    output.hex[i * 2 + 1] = digits[low];
  }
  output.hex[length * 2] = '\0';
  if (!nonzero) return false;
  output.length = length;
  return true;
}

} // namespace U1
