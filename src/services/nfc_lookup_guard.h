#pragma once

#include <stdint.h>
#include <string.h>

inline bool nfcLookupCurrent(uint32_t request, uint32_t liveRequest,
                             uint32_t backend, uint32_t liveBackend, bool online,
                             bool manual, bool present, const char* chip, const char* liveChip) {
  return request == liveRequest && backend == liveBackend && online &&
         (manual || (present && strcmp(chip, liveChip) == 0));
}
