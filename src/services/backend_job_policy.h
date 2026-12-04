#pragma once

#include <stdint.h>

enum class BackendWork : uint8_t { Lookup, Inventory };
enum class BackendWait : uint8_t { None, Slot, Memory, Worker };

struct BackendMemory {
  uint32_t internalFree;
  uint32_t internalLargest;
  uint32_t psramFree;
  uint32_t psramLargest;
  bool hasPsram;
};

constexpr uint32_t backendRetryMs = 250;
constexpr uint32_t backendLogIntervalMs = 5000;

inline bool backendMemoryFits(const BackendMemory& memory, BackendWork work, bool tls) {
  const bool inventory = work == BackendWork::Inventory;
  // The stack is already reserved. TLS needs a larger contiguous allocation.
  uint32_t freeKiB = tls ? (inventory ? 48 : 44) : (inventory ? 36 : 24);
  uint32_t largestKiB = tls ? 16 : (inventory ? 12 : 8);
  if (!memory.hasPsram) {
    freeKiB += inventory ? 12 : 8;
    largestKiB += 4;
  }
  return memory.internalFree >= freeKiB * 1024 &&
         memory.internalLargest >= largestKiB * 1024 &&
         (!memory.hasPsram || !inventory ||
          (memory.psramFree >= 256 * 1024 && memory.psramLargest >= 64 * 1024));
}

inline bool backendElapsed(uint32_t now, uint32_t last, uint32_t period) {
  return now - last >= period;
}
