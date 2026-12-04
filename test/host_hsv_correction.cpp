#include "services/hsv_correction.h"
#include "services/optical_model.h"
#include "services/filament_color_edit.h"
#include <cassert>
#include <cstring>

int main() {
  const struct { uint8_t input[3]; const char* expected; } cases[] = {
    {{0x00,0x00,0x00},"000000"}, {{0xEE,0xF2,0xF3},"EDF2F3"},
    {{0xDD,0x6C,0x27},"DD0019"}, {{0x00,0x43,0x91},"004391"},
    {{0xC1,0xAF,0x73},"C19D25"}, {{0xCE,0x95,0x94},"CE5B5A"}, {{0x5E,0xB4,0x9A},"08B480"},
  };
  uint8_t rgb[3];
  for (const auto& test : cases) {
    char hex[7];
    Optical::correctRgb(test.input,{},rgb);
    Optical::hex(rgb,hex);
    assert(!std::strcmp(hex,test.expected));
    Optical::correctRgb(test.input,{220,-30,false},rgb);
    assert(!std::memcmp(test.input,rgb,sizeof rgb));
    Optical::correctRgb(test.input,{100,0,true},rgb);
    assert(!std::memcmp(test.input,rgb,sizeof rgb));
  }
  for (unsigned g=0;g<256;++g) {
    const uint8_t gray[] = {uint8_t(g),uint8_t(g),uint8_t(g)};
    Optical::correctRgb(gray,{220,-30,true},rgb);
    assert(!std::memcmp(gray,rgb,sizeof rgb));
  }
  // Sweep hues around the whole RGB perimeter. Adjacent steps cross both
  // hue-weight boundaries and the 360° wrap without a value jump.
  uint8_t previous[] = {255,0,0};
  for (int i=0;i<1530;++i) {
    const uint8_t x = i%255, y = 255-x;
    const uint8_t around[][3] = {{255,x,0},{y,255,0},{0,255,x},{0,y,255},{x,0,255},{255,0,y}};
    Optical::correctRgb(around[i/255],{220,-30,true},rgb);
    assert(std::max({rgb[0],rgb[1],rgb[2]})==255);
    for (int c=0;c<3;++c) assert(std::abs(int(rgb[c])-previous[c])<=4);
    std::memcpy(previous,rgb,sizeof rgb);
  }
  assert(!Optical::correctionValid({225,-30,true}));
  assert(!Optical::correctionValid({100,-31,true}));
  assert(Optical::unpackCorrection(0).saturation==200);
  assert(Optical::unpackCorrection(0xC120C8).brightness==100);
  assert(Optical::unpackCorrection(Optical::packCorrection({175,-20,true,125})).brightness==125);
  const uint8_t gray[]{200,200,200}, black[]{0,0,0};
  Optical::HsvClipping clipping;
  Optical::correctRgb(gray,{200,-30,true,130},rgb,&clipping);
  assert(rgb[0]==255 && rgb[1]==255 && rgb[2]==255);
  assert(clipping.value && !clipping.saturation);
  const uint8_t yellow[]{255,255,0};
  Optical::correctRgb(yellow,{},rgb,&clipping);
  assert(clipping.saturation && !clipping.value);
  for (auto channel : clipping.rgb) assert(channel==Optical::ChannelClipping::None);
  Optical::ChannelClipping channel;
  assert(Optical::encodeSrgb(0.99999f,&channel)==255 && channel==Optical::ChannelClipping::None);
  Optical::ColorProfile detailOnly{{200,-30,false},{135,7,10,120,107,90,true}};
  Optical::correctProfile(yellow,detailOnly,rgb,&clipping);
  assert(clipping.saturation && clipping.value);
  detailOnly.detail.enabled=false;
  Optical::correctProfile(yellow,detailOnly,rgb,&clipping);
  assert(!clipping.saturation && !clipping.value && !std::memcmp(yellow,rgb,sizeof rgb));
  Optical::correctRgb(gray,{200,-30,true,80},rgb);
  assert(rgb[0]==160 && rgb[1]==160 && rgb[2]==160);
  Optical::correctRgb(black,{200,-30,true,130},rgb);
  assert(!std::memcmp(black,rgb,sizeof rgb));
  assert(!Optical::correctionValid({200,-30,true,111}));

  // RGB and profile reported from the beta.5 pink filament measurement.
  const uint8_t pink[]={0xDE,0xA0,0x9E};
  const uint8_t expectedPink[]={0xFF,0x78,0x77};
  const Optical::ColorProfile pinkProfile{{185,-30,true,120},{}};
  Optical::correctRgb(pink,pinkProfile.base,rgb,&clipping);
  assert(!std::memcmp(expectedPink,rgb,sizeof rgb) && clipping.value);
  Optical::correctProfile(pink,pinkProfile,rgb,&clipping);
  assert(!std::memcmp(expectedPink,rgb,sizeof rgb) && !clipping.saturation && !clipping.value);

  // Only F1–F8 were supplied. Other fields here satisfy input validation
  // and do not enter the color calculation.
  Optical::Calibration cal{};
  cal.valid=true;
  const Optical::Channels ref[]={{21,83,62,118,486,463,220,105,514,34},
    {280,1265,949,1795,7464,7209,3432,1805,11089,964},{16,93,56,127,446,541,218,145,700,34}};
  std::memcpy(cal.reference,ref,sizeof ref);
  const Optical::Channels measured[]={{84,136,124,185,2283,3625,2611,1379,2000,20},
   {94,262,300,731,3733,3819,1748,920,2000,20},{84,426,481,1124,3261,2521,903,558,2000,20},
   {130,465,297,464,3089,3724,2063,1096,2000,20},{128,300,279,599,4289,4757,2358,1248,2000,20}};
  const char* beta2[]={"EC0019","C39F23","0BB981","D45858","E83F08"};
  for(int i=0;i<5;++i){
    uint8_t base[3], brighter[3]; char raw[7], normal[7], raised[7];
    assert(Optical::convert(cal,measured[i],base));
    Optical::hex(base,raw);
    Optical::correctRgb(base,{},rgb); Optical::hex(rgb,normal);
    Optical::correctRgb(base,{200,-30,true,115},brighter); Optical::hex(brighter,raised);
    assert(!std::strcmp(normal,beta2[i]));
    std::printf("%s %s %s\n",raw,normal,raised);
  }
  using namespace FilamentColorEdit;
  const Context active{10,7,3,"04:A1"};
  assert(active.matches(active));
  assert(!active.matches({11,7,3,"04:A1"}) && !active.matches({10,7,3,"04:B1"}));
  Inventory shared,reordered;
  shared.add(7);shared.add(8);reordered.add(7);reordered.add(9);
  assert(!shared.matches(reordered));
  int calls=0, reads=0;
  const auto verified=[&](){++reads;return true;};
  assert(writeVerified([](){return false;},[&](){++calls;return 200;},verified)==Outcome::Changed);
  assert(calls==0 && reads==0);
  assert(writeVerified([](){return true;},[&](){++calls;return 409;},verified)==Outcome::Rejected);
  assert(calls==1 && reads==0);
  assert(writeVerified([](){return true;},[&](){++calls;return -1;},[](){return false;})==Outcome::Unconfirmed);
  assert(writeVerified([](){return true;},[&](){++calls;return 200;},verified)==Outcome::Verified);
  assert(calls==3 && reads==1);
  Optical::ColorProfile extra{{200,-30,false},{}};
  extra.detail.enabled=true;
  const struct {uint32_t input,expected;} finals[]={
    {0x000000,0x000000},{0xFEFFFF,0xFEFFFF},{0xFF3F52,0xFF0400},{0xFFE773,0xF2D43F},
    {0x0052A4,0x0058AF},{0xF6B2B2,0xF6A59A},{0x00936C,0x008662},{0xFF9F84,0xFF9959},
    {0xEC0019,0xEC0200},{0xC39F23,0xBB9100},{0x0BB981,0x00A771},{0xD45858,0xD4412D},{0xE83F08,0xE85C00}
  };
  for(auto p:finals) {
    const uint8_t input[]={uint8_t(p.input>>16),uint8_t(p.input>>8),uint8_t(p.input)};
    Optical::correctProfile(input,extra,rgb);
    assert((uint32_t(rgb[0])<<16 | uint32_t(rgb[1])<<8 | rgb[2])==p.expected);
  }
  for(int i=0;i<256;++i) {
    const uint8_t gray[]={uint8_t(i),uint8_t(i),uint8_t(i)};
    Optical::correctProfile(gray,extra,rgb);
    assert(!std::memcmp(gray,rgb,sizeof rgb));
  }
  for(int i=0;i<=1530;++i) {
    const uint8_t x=i%255,y=255-x;
    const uint8_t around[][3]={{255,x,0},{y,255,0},{0,255,x},{0,y,255},{x,0,255},{255,0,y},{255,0,0}};
    Optical::correctProfile(around[i/255],extra,rgb);
    if(i) for(int j=0;j<3;++j) assert(std::abs(int(rgb[j])-previous[j])<=5);
    std::memcpy(previous,rgb,sizeof rgb);
  }
  const Optical::Channels newRef[]={{39,163,117,227,914,918,434,228,900,20},
   {288,1315,976,1908,7481,7501,3606,1862,11000,960},{27,131,86,189,675,781,359,234,700,34}};
  std::memcpy(cal.reference,newRef,sizeof newRef);
  const Optical::Channels chamber[]={{97,173,155,242,2429,3891,2879,1507,2000,20},
   {130,256,314,1049,5183,5357,2452,1251,2000,20},{72,480,259,391,959,915,449,423,2000,20},
   {144,539,343,568,3363,4135,2251,1167,2000,20},{49,237,237,727,1716,1322,492,324,2000,20},
   {135,361,305,686,4530,5232,2562,1332,2000,20},{27,131,86,188,675,781,359,234,700,34},
   {27,130,86,188,671,774,357,233,700,34},{288,1316,971,1898,7492,7465,3581,1846,11000,960}};
  extra.base={}; auto off=extra; off.detail.enabled=false;
  for(auto& raw:chamber) {
    uint8_t original[3], prior[3], unchanged[3]; char h[7],k[7];
    assert(Optical::convert(cal,raw,original));
    Optical::correctRgb(original,off.base,prior);
    Optical::correctProfile(original,off,unchanged);
    assert(!std::memcmp(prior,unchanged,sizeof prior));
    Optical::correctProfile(original,extra,rgb);
    Optical::hex(prior,h);Optical::hex(rgb,k);
    std::printf("11E %s %s\n",h,k);
  }
}
