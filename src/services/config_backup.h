#pragma once

#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <ArduinoJson.h>

namespace ConfigBackup {
constexpr size_t maxJson = 8192;
enum class Outcome : uint8_t { None, Pending, Restored, Reverted };

bool exportTo(JsonDocument& doc);
bool parse(JsonDocument& doc,const char* text,size_t length);
bool validate(JsonDocument& doc);
bool destinationsSafe(const JsonDocument& selected);
bool stage(const JsonDocument& selected);
bool recoverAtBoot();
Outcome outcome();
}
#endif
