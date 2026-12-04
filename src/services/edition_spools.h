#pragma once

#ifdef FILAMENT_HUB_U1
#include <Arduino.h>
#include <ArduinoJson.h>
#include "filament_color_edit.h"

enum class EditionSpoolAction { List, Vendors, Create, InspectColor, UpdateColor, ColorInventory };

// Owned by the caller until the backend worker accepts its copy.
struct EditionSpoolRequest {
  EditionSpoolAction action = EditionSpoolAction::Create;
  uint32_t offset = 0;
  int filament = 0;
  float weight = 0;
  float tare = 0;
  float remaining = -1;
  float density = 0;
  float diameter = 0;
  int nozzle = -1;
  int bed = -1;
  uint32_t placement = 0;
  bool measured = false;
  char uid[24]{};
  float gross = 0;
  char vendor[65]{};
  char name[65]{};
  char material[33]{};
  char color[7]{};
  char key[49]{};
};

struct EditionSpoolPad {
  char uid[24]{};
  uint32_t placement = 0;
  uint32_t updated = 0;
  uint32_t placedAt = 0;
  int weightSpool = 0;
  float gross = 0;
  bool unknown = false;
  bool calibrated = false;
  bool stable = false;
  int spool = 0, filament = 0;
};

#ifdef SPOOLMANSCALE_GUITION
FilamentColorEdit::Context editionColorContext();
const char* editionColorBackendBlock();
constexpr unsigned editionColorPageSize = 4;
uint32_t editionListColorSpools(uint32_t offset, int spool, const char* name);
uint32_t editionInspectColor(const FilamentColorEdit::Target& target, const char* hex);
uint32_t editionUpdateColor(const FilamentColorEdit::Target& target, uint32_t token, const char* hex);
#endif

bool editionReadSpoolRequest(JsonObjectConst json, EditionSpoolRequest& request);
EditionSpoolPad editionSpoolPad();
void editionPublishSpoolPad(bool stable);
void editionInvalidateSpoolPad();
uint32_t editionStartSpoolJob(const EditionSpoolRequest& request);
void editionSpoolTick();
const char* editionSpoolResult(uint32_t id);
#endif
