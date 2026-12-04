#pragma once

#ifdef FHS_AUDIO_GUITION
#include "hardware/audio_feedback.h"

struct AudioToggle {
  const char* key;
  const char* label;
  bool Audio::Settings::*value;
};

inline constexpr AudioToggle audioToggles[] = {
    {"enabled", "Audio", &Audio::Settings::enabled},
    {"touch", "Touch feedback", &Audio::Settings::touch},
    {"nfc", "NFC detection", &Audio::Settings::nfc},
    {"success", "Operation success", &Audio::Settings::success},
    {"error", "Operation errors", &Audio::Settings::error},
    {"startup", "Startup sound", &Audio::Settings::startup},
};

void showAudioScreen();
void closeAudioScreen();
void audioScreenTick();
#else
inline void closeAudioScreen() {}
inline void audioScreenTick() {}
#endif
