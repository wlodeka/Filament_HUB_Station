#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "color_clipping.h"

namespace Optical {
struct Correction { int saturation = 200, hue = -30; bool enabled = true; int brightness = 100; };
struct DetailCorrection {
  int saturation=135, red=7, orange=10, yellow=95, blue=107, green=90;
  bool enabled=false;
};
struct ColorProfile { Correction base; DetailCorrection detail; };
struct HsvClipping {
  RgbClipping rgb{};
  bool saturation = false;
  bool value = false;
};
constexpr bool detailValid(DetailCorrection d) {
  return d.saturation>=100 && d.saturation<=180 && d.saturation%5==0 &&
    d.red>=-15 && d.red<=20 && d.orange>=-15 && d.orange<=30 &&
    d.yellow>=80 && d.yellow<=120 && d.blue>=80 && d.blue<=130 && d.green>=80 && d.green<=130;
}
// 5 + 6 + 6 + 6 + 6 + 6 + 1 bits, stored with the base in one record.
constexpr uint64_t packDetail(DetailCorrection d) {
  return uint64_t(d.saturation/5-20) | (uint64_t(d.red+15)<<5) |
    (uint64_t(d.orange+15)<<11) | (uint64_t(d.yellow-80)<<17) |
    (uint64_t(d.blue-80)<<23) | (uint64_t(d.green-80)<<29) | (uint64_t(d.enabled)<<35);
}
constexpr DetailCorrection unpackDetail(uint64_t value) {
  return {100+5*int(value&31),int((value>>5)&63)-15,int((value>>11)&63)-15,
    80+int((value>>17)&63),80+int((value>>23)&63),80+int((value>>29)&63),bool((value>>35)&1)};
}
constexpr bool correctionValid(Correction c) {
  return c.saturation >= 100 && c.saturation <= 220 && c.saturation % 5 == 0 &&
         c.hue >= -30 && c.hue <= 0 && c.brightness >= 80 &&
         c.brightness <= 130 && c.brightness % 5 == 0;
}
constexpr uint32_t packCorrection(Correction c) {
  return 0xC2000000u | (uint32_t((c.brightness-80)/5) << 14) |
         (uint32_t(c.enabled) << 13) | (uint32_t(c.hue + 30) << 8) | uint32_t(c.saturation);
}
constexpr Correction unpackCorrection(uint32_t value) {
  const bool legacy = (value & 0xFFFFC000u) == 0xC10000u;
  const Correction c{int(value & 255), int((value >> 8) & 31) - 30, bool(value & 0x2000),
                     legacy ? 100 : 80 + 5 * int((value >> 14) & 15)};
  return (legacy || (value & 0xFFFC0000u) == 0xC2000000u) && correctionValid(c) ? c : Correction{};
}
inline void hsvToRgb(float h,float s,float v,uint8_t (&output)[3], RgbClipping* clipping = nullptr) {
  const float chroma=v*s, sector=h/60.0f;
  const float x=chroma*(1.0f-std::fabs(std::fmod(sector,2.0f)-1.0f));
  const float rgb[6][3]={{chroma,x,0},{x,chroma,0},{0,chroma,x},
                        {0,x,chroma},{x,0,chroma},{chroma,0,x}};
  const float offset=v-chroma;
  for(int i=0;i<3;++i) {
    const float channel=rgb[std::min(5,int(sector))][i]+offset;
    if (clipping) (*clipping)[i]=channelClipping(channel);
    output[i]=uint8_t(std::lround(255*std::clamp(channel,0.0f,1.0f)));
  }
}
inline void rgbToHsv(const uint8_t (&input)[3],float& h,float& s,float& v) {
  const float r = input[0] / 255.0f, g = input[1] / 255.0f, b = input[2] / 255.0f;
  v=std::max({r,g,b});
  const float delta=v-std::min({r,g,b});
  if(delta==0){h=s=0;return;}
  s=delta/v;
  h=60.0f*(v==r?(g-b)/delta:v==g?2+(b-r)/delta:4+(r-g)/delta);
  if(h<0) h+=360.0f;
}
inline void correctRgb(const uint8_t (&input)[3], Correction c, uint8_t (&output)[3],
                       HsvClipping* clipping = nullptr) {
  if (clipping) *clipping = {};
  for(int i=0;i<3;++i) output[i]=input[i];
  if(!c.enabled || !correctionValid(c)) return;
  float h,s,v;
  rgbToHsv(input,h,s,v);
  const float brightness = v * c.brightness / 100.0f;
  if (clipping) clipping->value = brightness > 1.0f;
  const float target = std::min(1.0f, brightness);
  if (s == 0) {
    for (auto& channel : output) channel = uint8_t(std::lround(255 * target));
    return;
  }
  const float weight = std::max(0.0f, 1.0f - std::fabs(h - 23.0f) / 23.0f) *
                       std::min(1.0f, s * 2.0f);
  h = std::fmod(h + c.hue * weight + 360.0f, 360.0f);
  const float saturation = s * (1.0f + (c.saturation / 100.0f - 1.0f) * std::min(1.0f, s * 5.0f));
  if (clipping) clipping->saturation = saturation > 1.0f;
  hsvToRgb(h,std::min(1.0f,saturation),target,output,clipping ? &clipping->rgb : nullptr);
}
inline void correctProfile(const uint8_t (&input)[3], ColorProfile p, uint8_t (&out)[3],
                           HsvClipping* detailClipping = nullptr) {
  correctRgb(input,p.base,out);
  if (detailClipping) *detailClipping = {};
  const auto d=p.detail;
  if(!d.enabled || !detailValid(d)) return;
  float h,s,v;
  rgbToHsv(out,h,s,v);
  if(s==0) return;
  const auto weight=[h](float center,float width){
    const float distance=std::fabs(h-center);
    return std::max(0.0f,1.0f-std::min(distance,360.0f-distance)/width);
  };
  const float protect=std::min(1.0f,s*5.0f);
  const float deltaH=d.red*weight(354,19)+d.orange*weight(13,17);
  const float gain=1.0f+protect*((d.yellow/100.0f-1)*weight(50,25)
     +(d.blue/100.0f-1)*weight(210,40)+(d.green/100.0f-1)*weight(160,35));
  h=std::fmod(h+deltaH*protect+360.0f,360.0f);
  const float saturation=s*(1.0f+(d.saturation/100.0f-1)*protect);
  const float brightness=v*gain;
  if (detailClipping) {
    detailClipping->saturation = saturation > 1.0f;
    detailClipping->value = brightness > 1.0f;
  }
  hsvToRgb(h,std::min(1.0f,saturation),std::min(1.0f,brightness),out,
           detailClipping ? &detailClipping->rgb : nullptr);
}
}
