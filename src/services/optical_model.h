#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "color_clipping.h"

namespace Optical {
struct Profile { uint8_t gain = 7, ms = 50, current = 10; };
inline bool operator==(Profile a, Profile b) {
  return a.gain == b.gain && a.ms == b.ms && a.current == b.current;
}
using Channels = uint16_t[10];
struct Calibration {
  Profile profile{};
  bool valid = false;
  Channels reference[3]{};
};
inline bool profileValid(Profile p) {
  return p.gain <= 10 && p.ms >= 5 && p.ms <= 100 && p.current >= 4 &&
         p.current <= 10 && p.current % 2 == 0;
}
inline uint16_t ceiling(Profile p) { return (uint32_t(p.ms) * 100000 + 139) / 278; }
inline bool signalValid(const Channels& raw, Profile p) {
  if (!raw[8]) return false;
  for (auto v : raw) if (v >= ceiling(p)) return false;
  return true;
}
inline bool referenceValid(const Calibration& cal, unsigned stage) {
  if (!profileValid(cal.profile) || stage > 2) return false;
  for (unsigned i = 0; i <= stage; ++i)
    if (!signalValid(cal.reference[i], cal.profile)) return false;
  if (!stage) return true;
  const auto& empty = cal.reference[0];
  const auto& white = cal.reference[1];
  const auto& black = cal.reference[2];
  if (white[8] <= empty[8] + 128 || (stage == 2 && black[8] * 2u >= white[8])) return false;
  for (unsigned i = 0; i < 8; ++i)
    if (white[i] <= empty[i] + 12 || (stage == 2 && white[i] <= black[i] + 12)) return false;
  return true;
}
inline uint8_t encodeSrgb(float level, ChannelClipping* clipping = nullptr) {
  if (clipping) *clipping = channelClipping(level);
  level = std::clamp(level, 0.0f, 1.0f);
  return uint8_t(std::lround(255 * (level <= 0.0031308f ? 12.92f * level :
                                  1.055f * std::pow(level, 1.0f / 2.4f) - 0.055f)));
}
inline bool convert(const Calibration& cal, const Channels& raw, uint8_t (&rgb)[3],
                    RgbClipping* clipping = nullptr) {
  if (!cal.valid || !referenceValid(cal, 2) || !signalValid(raw, cal.profile)) return false;
  // CIE 1931 observers sampled at the eight nominal centers, with
  // midpoint bin widths. White-normalized XYZ is scaled to D65.
  constexpr float cmf[8][3] = {
    {.07763f,.00218f,.37130f}, {.34806f,.0298f,1.78260f}, {.09564f,.13902f,.81295f},
    {.02910f,.60820f,.11170f}, {.51205f,1,.00575f}, {1.02630f,.757f,.00110f},
    {.64240f,.265f,0}, {.04677f,.017f,0}
  };
  constexpr float widths[] = {30,32.5f,35,37.5f,37.5f,37.5f,45,50};
  constexpr float d65[] = {.95047f,1,1.08883f};
  float xyz[3]{}, whiteXyz[3]{};
  for (unsigned i = 0; i < 8; ++i) {
    const int black = cal.reference[2][i], white = cal.reference[1][i];
    // The sample changes reflections. Empty chamber estimates the common
    // portion only. The remainder is anchored to the actual black sample.
    const int background = std::min(int(cal.reference[0][i]), black);
    const int blackResidual = black - background;
    const float relative = std::max(0, int(raw[i]) - background - blackResidual) / float(white - black);
    for (unsigned axis = 0; axis < 3; ++axis) {
      const float weight = cmf[i][axis] * widths[i];
      xyz[axis] += relative * weight;
      whiteXyz[axis] += weight;
    }
  }
  for (unsigned axis = 0; axis < 3; ++axis) xyz[axis] *= d65[axis] / whiteXyz[axis];
  rgb[0] = encodeSrgb(3.2404542f*xyz[0] - 1.5371385f*xyz[1] - .4985314f*xyz[2],
                      clipping ? &(*clipping)[0] : nullptr);
  rgb[1] = encodeSrgb(-.9692660f*xyz[0] + 1.8760108f*xyz[1] + .0415560f*xyz[2],
                      clipping ? &(*clipping)[1] : nullptr);
  rgb[2] = encodeSrgb(.0556434f*xyz[0] - .2040259f*xyz[1] + 1.0572252f*xyz[2],
                      clipping ? &(*clipping)[2] : nullptr);
  return true;
}
inline void hex(const uint8_t (&rgb)[3], char (&out)[7]) {
  std::snprintf(out, sizeof out, "%02X%02X%02X", unsigned(rgb[0]), unsigned(rgb[1]), unsigned(rgb[2]));
}
// V1: version, validity, gain, integration, current, three little-endian arrays.
inline constexpr size_t encodedSize = 131;
inline void encode(const Calibration& cal, char (&text)[encodedSize]) {
  constexpr char digits[] = "0123456789ABCDEF";
  size_t offset = 0;
  const auto put = [&](uint8_t b) { text[offset++] = digits[b >> 4]; text[offset++] = digits[b & 15]; };
  put(1); put(cal.valid); put(cal.profile.gain); put(cal.profile.ms); put(cal.profile.current);
  for (const auto& reference : cal.reference)
    for (uint16_t v : reference) { put(v & 255); put(v >> 8); }
  text[offset] = 0;
}
inline bool decode(const char* text, size_t length, Calibration& out) {
  if (length != encodedSize - 1) return false;
  size_t offset = 0;
  const auto digit = [](char c) { return c >= '0' && c <= '9' ? c-'0' : c >= 'A' && c <= 'F' ? c-'A'+10 : -1; };
  const auto get = [&]() { const auto h = digit(text[offset++]); const auto l = digit(text[offset++]); return h*16+l; };
  for (size_t i = 0; i < length; ++i) if (digit(text[i]) < 0) return false;
  if (get() != 1) return false;
  const int valid = get();
  Calibration loaded{};
  loaded.valid = valid == 1;
  loaded.profile = {uint8_t(get()),uint8_t(get()),uint8_t(get())};
  for (auto& reference : loaded.reference)
    for (auto& v : reference) { const int lo = get(); v = lo | (get() << 8); }
  if (valid > 1 || !profileValid(loaded.profile) || (loaded.valid && !referenceValid(loaded, 2))) return false;
  out = loaded;
  return true;
}
}
