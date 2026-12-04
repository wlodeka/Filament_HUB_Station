#pragma once
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <stdint.h>

namespace Spectrum {
struct Reading {
  const char* status = "missing";
  uint16_t channels[10]{};
  uint16_t saturated = 0;
  uint16_t ceiling = 0;
  uint32_t elapsed = 0;
  bool present = false, busy = false, valid = false, ledUnconfirmed = false;
};
constexpr bool settingsValid(int gain, int ms, int current) {
  return gain >= 0 && gain <= 10 && ms >= 5 && ms <= 100 &&
         current >= 4 && current <= 10 && current % 2 == 0;
}
const Reading& reading();
bool start(int gain, int ms, int current, bool light);
void cancel();
void tick();
}
#endif
