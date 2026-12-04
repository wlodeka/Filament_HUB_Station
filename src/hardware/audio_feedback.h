#pragma once

#include <stdint.h>

namespace Audio {

enum class Event : uint8_t { Touch, Nfc, Success, Error, Startup, Test };

#ifdef FHS_AUDIO_GUITION
struct Settings {
  bool enabled = false;
  bool touch = true;
  bool nfc = true;
  bool success = true;
  bool error = true;
  bool startup = false;
  uint8_t volume = 20;
};

// Producers run in the application loop, including the WebPanel handlers.
Settings settings();
bool save(const Settings& next);
void begin();
void tick();
bool play(Event event);
void tagSeen(const uint8_t* uid, uint8_t size);
void tagRemoved();
void calibrationSaved(float factor);
#else
inline void begin() {}
inline void tick() {}
inline bool play(Event) { return false; }
inline void tagSeen(const uint8_t*, uint8_t) {}
inline void tagRemoved() {}
inline void calibrationSaved(float) {}
#endif

inline void result(bool ok) { play(ok ? Event::Success : Event::Error); }

}  // namespace Audio
