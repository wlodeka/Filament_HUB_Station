#pragma once

#include <stdint.h>

namespace U1 {

constexpr int channelCount = 4;
constexpr uint32_t staleMs = 9000;

enum class Link : uint8_t { Disabled, Waiting, Online, Offline, Incompatible };
enum class AssignTagKind : uint8_t { None, Ntag, Snapmaker };

struct Channel {
  int spoolId = -1;
  int afcId = -1;
  uint8_t logicalMask = 0;
  char name[64]{};
  char vendor[40]{};
  char material[24]{};
  char color[7]{};
  float grams = 0;
  bool hasWeight = false;
  bool archived = false;
  bool metadata = false;
  uint32_t metadataAt = 0;
};

struct Snapshot {
  Channel channel[channelCount]{};
  int mapping[channelCount]{-1, -1, -1, -1};
  int active = -1;
  char state[24]{};
  char klippy[24]{};
  bool hasData = false;
  bool mappingComplete = false;
  bool afcAgrees = false;
  bool stockReady = false;
  uint32_t stockBridgeAt = 0;
  bool stockBridgeOnline = false;
  bool stockPrinterOnline = false;
  bool stockPending = false;
  bool stockMotionPending = false;
  bool stockEditable[channelCount]{};
  bool stockVerified[channelCount]{};
  bool idle = false;
  bool sdIdle = false;
  bool notPaused = false;
  uint32_t updatedAt = 0;
  Link printer = Link::Disabled;
  Link inventory = Link::Disabled;
  int printerCode = 0;
  int inventoryCode = 0;
  uint32_t workerStackFree = 0;
};

// Derive the inverse without dropping repeated logical tools. Duplicate or
// missing entries are meaningful for display but cannot qualify a write.
inline bool mapTools(const int (&tools)[channelCount], Channel (&channels)[channelCount]) {
  for (auto& channel : channels) channel.logicalMask = 0;
  bool bijective = true;
  for (int t = 0; t < channelCount; ++t) {
    const int e = tools[t];
    if (e < 0 || e >= channelCount) {
      bijective = false;
      continue;
    }
    if (channels[e].logicalMask) bijective = false;
    channels[e].logicalMask |= 1 << t;
  }
  return bijective;
}

} // namespace U1
