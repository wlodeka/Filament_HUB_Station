#pragma once
#include <cstdint>
#include <cstring>

namespace FilamentColorEdit {
inline bool validHex(const char* hex) {
  if (!hex || std::strlen(hex) != 6) return false;
  for (int i=0;i<6;++i) {
    const char c = hex[i];
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}
struct Context {
  uint32_t placement = 0;
  int spool = 0, filament = 0;
  char uid[24]{};
  bool matches(const Context& other) const {
    return placement && spool > 0 && filament > 0 && uid[0] &&
           placement == other.placement && spool == other.spool && filament == other.filament &&
           std::strcmp(uid,other.uid) == 0;
  }
};
enum class Source : uint8_t { Lcd, Web };
struct Target {
  // A positive explicit selection is the inventory path. NFC carries its
  // independent placement and binding from the scale.
  Context nfc;
  int inventorySpool = 0;
  uint32_t measurement = 0;
  Source source = Source::Lcd;
  int spool() const { return inventorySpool ? inventorySpool : nfc.spool; }
  bool valid(const Context& live) const {
    return measurement && (inventorySpool ? inventorySpool > 0 && !nfc.placement && !nfc.spool &&
      !nfc.filament && !nfc.uid[0] : nfc.matches(live));
  }
  bool matches(const Target& other) const {
    return source == other.source && measurement == other.measurement &&
           inventorySpool == other.inventorySpool && (inventorySpool || nfc.matches(other.nfc));
  }
};
struct Inventory {
  int count = 0;
  uint64_t hash = 14695981039346656037ull;
  void add(int id) { ++count; hash = (hash ^ uint32_t(id)) * 1099511628211ull; }
  bool matches(const Inventory& other) const { return count && count == other.count && hash == other.hash; }
};
enum class Outcome { Changed, Rejected, Unconfirmed, Verified };
template<class Ready, class Patch, class Verify>
Outcome writeVerified(Ready ready, Patch patch, Verify verify) {
  if (!ready()) return Outcome::Changed;
  const int code = patch();
  if (code >= 400 && code < 500) return Outcome::Rejected;
  return verify() ? Outcome::Verified : Outcome::Unconfirmed;
}
}
