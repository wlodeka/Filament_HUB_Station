#pragma once

#include "u1_model.h"

namespace U1 {

constexpr int originSize = 96;

struct Settings {
  char origin[originSize]{};
  char bridge[originSize]{};
  bool stock = false;
  bool enabled = false;
  bool experimentalAssign = false;
};

struct Candidate {
  int spoolId = 0;
  char name[64]{};
};

void load();
void tick();
const Settings& settings();
bool normalizeOrigin(const char* input, char (&out)[originSize]);
bool save(bool enabled, const char* origin, bool experimentalAssign);
bool saveIntegration(bool enabled, const char* origin, bool experimentalAssign,
                     bool stock, const char* bridge);
bool testConnection();
int stockWeight(const char* inventory, int spool, float remaining, float gross,
                const char* lastUsed, uint32_t timeoutMs);
const Snapshot& snapshot();
bool stale(uint32_t now);
const char* linkText(Link link);
void formatTools(uint8_t mask, char (&out)[12]);

// Called on the application task from the existing NFC/Spoolman lookup path.
void noteTag(const char* uid, AssignTagKind kind);
void noteTagMiss();
void forgetTag();
void noteCandidate(const char* uid, AssignTagKind kind, int id, const char* name);
Candidate candidate();
bool assignAllowed(int channel);
bool requestAssign(int channel);
bool assignByIdAllowed(int channel, int id);
// Single-use confirmation, separate for the touchscreen and WebPanel.
int previewById(int channel, int id, bool web, Channel& spool, uint32_t& ticket);
bool confirmById(int channel, int id, bool web, uint32_t ticket);
bool assigning();
const char* externalRfidStatus();
void assignStatus(char (&text)[96], bool localize = false);

} // namespace U1
