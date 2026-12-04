#pragma once
#include <cstdint>

namespace Optical {
enum class ChannelClipping : uint8_t { None, Low, High };
using RgbClipping = ChannelClipping[3];

inline ChannelClipping channelClipping(float value) {
  if (value < 0.0f) return ChannelClipping::Low;
  if (value > 1.0f) return ChannelClipping::High;
  return ChannelClipping::None;
}
}
