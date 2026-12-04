// Headless LVGL test for Settings, the analyzer and the optical controller.
// Link settings_screen.cpp, subheader.cpp, u1_view.cpp, optical_color.cpp,
// theme.cpp, lang.cpp and edition_localization.cpp
// with the production LVGL/font sources, a stub Arduino.h and an empty Wire.h.
// An optional output directory captures actual LVGL renders as RGB PPM files.
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include "ui/color_screen.cpp"
#include "ui/settings_screen.h"
#include "ui/u1_view.h"
#include "lang.h"
#include "services/prefs_store.h"
#include "services/u1_service.h"

lv_obj_t *scr_settings, *scr_connection, *scr_scale_sub, *scr_display, *scr_system;
lv_obj_t* lbl_system_badge;
bool g_scale_fitted=true, sd_verbose;
bool nfc_ok=true, tag_present=false, sm_found=false;
char sm_vendor_g[32]="Filament Hub", sm_material_global[32]="PETG", sm_filament_name[32]="PETG Ocean";

namespace {
uint32_t elapsed;
Spectrum::Reading device;
std::string storedProfile;
unsigned writes;
const char* captureDirectory;
FilamentColorEdit::Context testPlacement;
uint32_t answerId;
unsigned colorWrites;
std::string colorAnswer;
uint8_t rendered[320][480][3];
constexpr Optical::Channels empty = {21,81,61,114,474,451,212,101,514,34};
constexpr Optical::Channels white = {269,1191,928,1692,7292,6952,3437,1821,11089,964};
constexpr Optical::Channels black = {14,43,32,62,206,195,118,63,319,20};
constexpr Optical::Channels red = {69,112,102,152,1882,2988,2119,1114,3538,283};

unsigned timerCount() {
  unsigned count=0;
  for(auto* t=lv_timer_get_next(nullptr);t;t=lv_timer_get_next(t)) ++count;
  return count;
}
void advance() {
  elapsed += 160;
  lv_timer_handler();
  Color::tick();
}
void click(lv_obj_t* object) {
  assert(object && !lv_obj_has_state(object,LV_STATE_DISABLED));
  lv_event_send(object,LV_EVENT_CLICKED,nullptr);
}
lv_obj_t* findButton(lv_obj_t* parent, const char* text) {
  for (uint32_t i=0;i<lv_obj_get_child_cnt(parent);++i) {
    auto* object=lv_obj_get_child(parent,i);
    if (lv_obj_check_type(object,&lv_btn_class)) {
      for (uint32_t j=0;j<lv_obj_get_child_cnt(object);++j) {
        auto* caption=lv_obj_get_child(object,j);
        if (lv_obj_check_type(caption,&lv_label_class) &&
            !strcmp(lv_label_get_text(caption),editionText(text))) return object;
      }
    }
    if (auto* found=findButton(object,text)) return found;
  }
  return nullptr;
}
void checkLabels(lv_obj_t* parent) {
  for (uint32_t i=0;i<lv_obj_get_child_cnt(parent);++i) {
    auto* object=lv_obj_get_child(parent,i);
    if (lv_obj_has_flag(object,LV_OBJ_FLAG_HIDDEN)) continue;
    if (lv_obj_check_type(object,&lv_label_class) && *lv_label_get_text(object)) {
      lv_area_t bounds, container;
      lv_obj_get_coords(object,&bounds);
      lv_obj_get_content_coords(parent,&container);
      if(bounds.x1<container.x1 || bounds.x2>container.x2 ||
         bounds.y1<container.y1 || bounds.y2>container.y2) {
        fprintf(stderr,"Clipped label: %s (%d %d %d %d) in (%d %d %d %d)\n",lv_label_get_text(object),
          bounds.x1,bounds.y1,bounds.x2,bounds.y2,container.x1,container.y1,container.x2,container.y2);
        abort();
      }
    }
    checkLabels(object);
  }
}
void verifyLayout(lv_obj_t* parent) {
  lv_obj_update_layout(parent);
  checkLabels(parent);
}
void flushDisplay(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* color) {
  if (captureDirectory) {
    for (int y=area->y1;y<=area->y2;++y) {
      for (int x=area->x1;x<=area->x2;++x,++color) {
        lv_color32_t rgb;
        rgb.full=lv_color_to32(*color);
        rendered[y][x][0]=rgb.ch.red;
        rendered[y][x][1]=rgb.ch.green;
        rendered[y][x][2]=rgb.ch.blue;
      }
    }
  }
  lv_disp_flush_ready(driver);
}
void capture(const char* name) {
  if (!captureDirectory) return;
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  const std::string file=std::string(captureDirectory)+"/"+name+".ppm";
  auto* output=std::fopen(file.c_str(),"wb");
  assert(output);
  std::fprintf(output,"P6\n480 320\n255\n");
  assert(std::fwrite(rendered,1,sizeof rendered,output)==sizeof rendered);
  assert(std::fclose(output)==0);
}
void checkSettings(bool present) {
  verifyLayout(scr_settings);
  const char* names[]={"Connectivity","Spools & Scale","Display","System","Color Analyzer"};
  const int count=present?5:4;
  lv_area_t cards[5];
  for (int i=0;i<count;++i) {
    auto* card=findButton(scr_settings,names[i]);
    assert(card && !lv_obj_has_flag(card,LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(card,LV_OBJ_FLAG_CLICKABLE));
    lv_obj_get_coords(card,&cards[i]);
    assert(cards[i].x1>=10 && cards[i].x2<=469 && cards[i].y1>=49 && cards[i].y2<=306);
    for (int prior=0;prior<i;++prior) {
      lv_area_t overlap;
      assert(!_lv_area_intersect(&overlap,&cards[i],&cards[prior]));
    }
    lv_area_t title, hint;
    lv_obj_get_coords(lv_obj_get_child(card,i==4?0:1),&title);
    lv_obj_get_coords(lv_obj_get_child(card,i==4?1:2),&hint);
    assert(title.y2<hint.y1 && title.x1==hint.x1);
  }
  auto* analyzer=findButton(scr_settings,"Color Analyzer");
  assert(lv_obj_has_flag(analyzer,LV_OBJ_FLAG_HIDDEN)!=present);
  assert(cards[count-1].y2==306);
}
void finishReading(const Optical::Channels& input) {
  for (int i=0;i<3;++i) {
    Color::tick();
    assert(device.busy);
    memcpy(device.channels,input,sizeof input);
    device.busy=false;
    device.valid=true;
    Color::tick();
  }
  advance();
}
}

extern "C" {
lv_mem_buf_arr_t lv_mem_buf;
void* lvMemAlloc(size_t size) {return malloc(size);}
void lvMemFree(void* ptr) {free(ptr);}
void* lvMemRealloc(void* ptr,size_t size) {return realloc(ptr,size);}
}
unsigned long millis() {return elapsed;}
void crumbSet(const char*) {}
bool otaWebUploadActive() {return false;}
void logSD(const char*) {}
void resetActivityTimer() {}
lv_obj_t* buildOverlayScreen() {
  auto* overlay=lv_obj_create(lv_scr_act());
  lv_obj_remove_style_all(overlay);
  lv_obj_set_size(overlay,480,320);
  lv_obj_set_style_bg_opa(overlay,LV_OPA_COVER,0);
  lv_obj_set_style_bg_color(overlay,lv_color_hex(UI_COL_GROUND),0);
  lv_obj_add_flag(overlay,LV_OBJ_FLAG_HIDDEN);
  return overlay;
}
void releaseScreen(lv_obj_t** overlay) {
  if (*overlay) lv_obj_del_async(*overlay);
  *overlay=nullptr;
}
void buildConnectionScreen() {scr_connection=buildOverlayScreen();}
void closeConnectionScreen() {releaseScreen(&scr_connection);}
void buildScaleSubScreen() {scr_scale_sub=buildOverlayScreen();}
void buildDisplayScreen() {scr_display=buildOverlayScreen();}
void buildSystemScreen() {scr_system=buildOverlayScreen();}
lv_obj_t* createUpdateBadge(lv_obj_t*) {return nullptr;}
void hideAllOverlays() {
  closeColorOverlay();
  for (auto* overlay:{scr_settings,scr_connection,scr_scale_sub,scr_display,scr_system})
    if (overlay) lv_obj_add_flag(overlay,LV_OBJ_FLAG_HIDDEN);
}
void showMainScreen() {
  hideAllOverlays();
  releaseScreen(&scr_settings);
}
bool lookupPending() {return false;}
bool lookupUnknownIsCertain() {return false;}
void fitLcdLabel(lv_obj_t* label, lv_coord_t width, bool centered, bool) {
  lv_obj_set_size(label,width,lv_obj_get_style_text_font(label,LV_PART_MAIN)->line_height);
  lv_label_set_long_mode(label,LV_LABEL_LONG_SCROLL_CIRCULAR);
  if (centered) lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);
}
namespace U1 {
Settings testSettings;
Snapshot testSnapshot;
const Settings& settings() {return testSettings;}
const Snapshot& snapshot() {return testSnapshot;}
bool stale(uint32_t) {return false;}
const char* linkText(Link link) {return link==Link::Online ? "Online" : "Offline";}
void formatTools(uint8_t mask, char (&out)[12]) {
  for (int i=0;i<channelCount;++i) {
    if (mask==(1u<<i)) {std::snprintf(out,sizeof out,"T%d",i);return;}
  }
  std::strcpy(out,"-");
}
Candidate candidate() {return {};}
bool assignAllowed(int) {return false;}
bool requestAssign(int) {assert(false);return false;}
void assignStatus(char (&text)[96],bool) {text[0]='\0';}
}
FilamentColorEdit::Context editionColorContext() {return testPlacement;}
const char* editionColorBackendBlock() {return nullptr;}
uint32_t editionListColorSpools(uint32_t, int, const char*) {
  colorAnswer=R"({"ok":true,"more":true,"spools":[{"id":16,"name":"PETG Ocean","vendor":"Filament Hub","material":"PETG","color":"228BE6"},{"id":17,"name":"PLA Pearl","vendor":"Filament Hub","material":"PLA","color":"F7E8E4"},{"id":18,"name":"ASA Graphite","vendor":"Filament Hub","material":"ASA","color":"282933"},{"id":19,"name":"PETG Flame","vendor":"Filament Hub","material":"PETG","color":"E2674D"}]})";
  return ++answerId;
}
uint32_t editionInspectColor(const FilamentColorEdit::Target& expected,const char* hex) {
  assert(expected.valid(testPlacement) && FilamentColorEdit::validHex(hex));
  JsonDocument doc;
  doc["ok"]=true; doc["token"]=42; doc["name"]="PETG Ocean"; doc["vendor"]="Filament Hub";
  doc["material"]="PETG"; doc["old"]="228BE6"; doc["count"]=3;
  doc["spool"]=expected.spool(); doc["next"]=hex;
  colorAnswer.clear(); serializeJson(doc,colorAnswer);
  return ++answerId;
}
uint32_t editionUpdateColor(const FilamentColorEdit::Target& expected,uint32_t token,const char* hex) {
  assert(expected.valid(testPlacement) && token==42 && FilamentColorEdit::validHex(hex));
  ++colorWrites;
  colorAnswer=R"({"ok":true})";
  return ++answerId;
}
const char* editionSpoolResult(uint32_t id) {return id==answerId ? colorAnswer.c_str() : nullptr;}
String prefsGetString(const char* key,const char*) {
  if (!strcmp(key,"optical_c4")) return storedProfile;
  Optical::Calibration c;
  c.valid=true;
  memcpy(c.reference[0],empty,sizeof empty);
  memcpy(c.reference[1],white,sizeof white);
  memcpy(c.reference[2],black,sizeof black);
  char encoded[Optical::encodedSize];
  Optical::encode(c,encoded);
  return encoded;
}
uint32_t prefsGetUInt(const char*,uint32_t fallback) {return fallback;}
bool prefsPutString(const char* key,const char* value) {
  if (!strcmp(key,"optical_c4")) storedProfile=value;
  ++writes;
  return true;
}
namespace Spectrum {
const Reading& reading() {return device;}
bool start(int,int,int,bool) {return device.busy=device.present;}
void cancel() {device.busy=device.valid=false;}
}

int main(int argc, char** argv) {
  if (argc>1) captureDirectory=argv[1];
  lv_init();
  static lv_color_t pixels[480*20];
  static lv_disp_draw_buf_t buffer;
  lv_disp_draw_buf_init(&buffer,pixels,nullptr,480*20);
  static lv_disp_drv_t driver;
  lv_disp_drv_init(&driver);
  driver.hor_res=480; driver.ver_res=320; driver.draw_buf=&buffer;
  driver.flush_cb=flushDisplay;
  lv_disp_drv_register(&driver);
  uiThemeBegin();
  auto* root=lv_scr_act();
  lv_obj_set_style_bg_color(root,lv_color_hex(UI_COL_GROUND),0);
  lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
  auto* header=lv_obj_create(root);
  lv_obj_remove_style_all(header);
  lv_obj_set_size(header,480,26);
  lv_obj_clear_flag(header,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(header,lv_color_hex(UI_COL_GROUND),0);
  lv_obj_set_style_bg_opa(header,LV_OPA_COVER,0);
  Color::tick();
  const unsigned baseline=timerCount();
  device.present=true;

  g_lang=LANG_PL;
  U1::testSettings.enabled=true;
  U1::testSnapshot.printer=U1::testSnapshot.inventory=U1::Link::Online;
  U1::testSnapshot.active=0;
  U1::testSnapshot.hasData=true;
  strcpy(U1::testSnapshot.state,"standby");
  const char* channelNames[]={"PETG Ocean with an unusually long filament name","PLA Pearl","ASA Graphite","PETG Flame"};
  const char* channelColors[]={"228BE6","F7E8E4","282933","E2674D"};
  for (int i=0;i<U1::channelCount;++i) {
    auto& ch=U1::testSnapshot.channel[i];
    ch.spoolId=16+i;
    ch.logicalMask=1u<<i;
    ch.hasWeight=true;
    ch.grams=720-i*93;
    strcpy(ch.name,channelNames[i]);
    strcpy(ch.vendor,"Filament Hub");
    strcpy(ch.material,i==1?"PLA":i==2?"ASA":"PETG");
    strcpy(ch.color,channelColors[i]);
  }
  auto* stationTitle=lv_label_create(header);
  u1BuildEntry(header,stationTitle);
  auto* stationEntry=lv_obj_get_child(header,1);
  assert(!strcmp(lv_label_get_text(lv_obj_get_child(stationEntry,0)),"SNAPMAKER U1"));
  click(stationEntry);
  auto* u1Screen=lv_obj_get_child(root,-2);
  assert(u1Screen!=header && !lv_obj_has_flag(u1Screen,LV_OBJ_FLAG_HIDDEN));
  verifyLayout(u1Screen);
  capture("LCD-snapmaker-u1-PL");
  auto* firstTile=lv_obj_get_child(u1Screen,2);
  lv_obj_t* nameLabel=nullptr;
  for (uint32_t i=0;i<lv_obj_get_child_cnt(firstTile);++i) {
    auto* label=lv_obj_get_child(firstTile,i);
    if (lv_obj_check_type(label,&lv_label_class) && !strncmp(lv_label_get_text(label),"PETG Ocean",10)) {
      nameLabel=label;
      break;
    }
  }
  assert(nameLabel && strcmp(lv_label_get_text(nameLabel),channelNames[0]));
  lv_label_set_text(nameLabel,"Sentinel");
  elapsed+=260;
  u1ViewTick();
  assert(!strcmp(lv_label_get_text(nameLabel),"Sentinel"));
  strcpy(U1::testSnapshot.channel[0].name,"PETG changed");
  elapsed+=260;
  u1ViewTick();
  assert(!strcmp(lv_label_get_text(nameLabel),"PETG changed"));
  u1HideView();
  assert(lv_obj_has_flag(u1Screen,LV_OBJ_FLAG_HIDDEN));

  for (int cycle=0;cycle<30;++cycle) {
    g_lang=cycle%2 ? LANG_PL : LANG_EN;
    if (g_lang==LANG_PL) assert(!strcmp(editionText("Connectivity"),"Połączenie"));
    buildSettingsScreen();
    lv_obj_clear_flag(scr_settings,LV_OBJ_FLAG_HIDDEN);
    checkSettings(true);
    if (cycle==1) capture("LCD-ustawienia-PL");
    device.present=false;
    settingsColorTick();
    checkSettings(false);
    if (cycle==1) capture("LCD-ustawienia-bez-AS7341-PL");
    device.present=true;
    settingsColorTick();
    checkSettings(true);
    const char* names[]={"Connectivity","Spools & Scale","Display","System"};
    lv_obj_t** destinations[]={&scr_connection,&scr_scale_sub,&scr_display,&scr_system};
    for (unsigned i=0;i<4;++i) {
      click(findButton(scr_settings,names[i]));
      assert(*destinations[i] && !lv_obj_has_flag(*destinations[i],LV_OBJ_FLAG_HIDDEN));
      assert(lv_obj_has_flag(scr_settings,LV_OBJ_FLAG_HIDDEN));
      lv_obj_add_flag(*destinations[i],LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(scr_settings,LV_OBJ_FLAG_HIDDEN);
    }
    click(findButton(scr_settings,"Color Analyzer"));
    assert(technical && lv_obj_get_parent(screen)==scr_settings);
    click(findButton(technical,LV_SYMBOL_LEFT));
    advance();
    assert(!screen && !timer);
    click(findButton(scr_settings,LV_SYMBOL_CLOSE));
    advance();
    assert(!scr_settings && timerCount()==baseline);
  }

  for (int cycle=0;cycle<30;++cycle) {
    g_lang=cycle%2 ? LANG_PL : LANG_EN;
    openColorFromHeader(header);
    assert(screen && colorHeaderActive() && timerCount()==baseline+1);
    verifyLayout(screen);
    assert(!lv_obj_has_flag(emptySwatch,LV_OBJ_FLAG_HIDDEN));
    assert(lv_obj_has_state(useBtn,LV_STATE_DISABLED));
    if (cycle==1) capture("LCD-kolor-przed-pomiarem-PL");
    for (auto* bar:bars) assert(lv_obj_has_flag(bar,LV_OBJ_FLAG_HIDDEN));
    device.present=false; advance();
    assert(colorHeaderActive() && lv_obj_has_state(measureBtn,LV_STATE_DISABLED));
    device.present=true; advance();
    click(measureBtn);
    finishReading(red);
    assert(ownColor() && !lv_obj_has_flag(bars[0],LV_OBJ_FLAG_HIDDEN));
    assert(lv_obj_has_flag(emptySwatch,LV_OBJ_FLAG_HIDDEN));
    assert(!strcmp(lv_label_get_text(bandValues[0]),"69"));
    if (cycle==1) {
      u1ViewTick();
      verifyLayout(screen);
      capture("LCD-analizator-PL");
    }
    const uint32_t id=job;
    click(manualBtn);
    verifyLayout(adjustPanel);
    click(findButton(adjustPanel,"Cancel"));
    advance();
    assert(!manualHex[0]);
    click(manualBtn);
    lv_slider_set_value(controls[0],77,LV_ANIM_OFF);
    lv_event_send(controls[0],LV_EVENT_VALUE_CHANGED,nullptr);
    click(findButton(adjustPanel,"Use color"));
    advance();
    assert(Color::lastMeasurement().result.id==id && !strcmp(manualHex,Color::lastMeasurement().manualLcdHex));
    if (cycle%3==0) click(findButton(screen,"Back"));
    else closeColorOverlay();
    advance();
    assert(!screen && !timer && timerCount()==baseline);

    auto* setup=panelBox(root);
    openColorSetup(setup);
    verifyLayout(technical);
    if (cycle==1) capture("LCD-ustawienia-analizatora-PL");
    auto* back=findButton(technical,LV_SYMBOL_LEFT);
    click(findButton(technical,"Optical Calibration"));
    verifyLayout(calPanel);
    if (cycle==1) capture("LCD-kalibracja-optyczna-PL");
    assert(!findButton(calPanel,"Edit Color") && !findButton(calPanel,"Use color"));
    const auto session=token;
    click(calCapture); Color::tick();
    assert(device.busy);
    click(calBack); advance();
    assert(!calPanel && !device.busy && Color::calibrationStage(session)<0 && Color::calibrated());
    assert(writes==unsigned(cycle));
    click(findButton(technical,"Optical parameters")); verifyLayout(opticsPanel);
    click(findButton(opticsPanel,"Cancel")); advance();
    click(findButton(technical,"Diagnostics")); verifyLayout(opticsPanel);
    click(findButton(opticsPanel,"Back")); advance();

    click(findButton(technical,"Color Correction")); verifyLayout(adjustPanel);
    assert(!adjustDirty && lv_slider_get_value(controls[0])==(Color::correction().saturation-100)/5);
    assert(!findButton(adjustPanel,"Next page"));
    click(findButton(adjustPanel,"Advanced color correction"));
    assert(adjustmentPage==1);
    verifyLayout(adjustPanel);
    if (cycle==1) capture("LCD-korekcja-zaawansowana-PL");
    lv_obj_add_state(adjustEnable,LV_STATE_CHECKED);
    lv_slider_set_value(controls[0],8,LV_ANIM_OFF);
    lv_event_send(controls[0],LV_EVENT_VALUE_CHANGED,nullptr);
    assert(adjustDirty && pendingProfile.detail.enabled && pendingProfile.detail.saturation==140);
    click(findButton(adjustPanel,"Next page"));
    assert(adjustmentPage==2);
    verifyLayout(adjustPanel);
    click(findButton(adjustPanel,"Previous page"));
    assert(lv_obj_has_state(adjustEnable,LV_STATE_CHECKED) && lv_slider_get_value(controls[0])==8);
    click(findButton(adjustPanel,"Base correction"));
    assert(adjustmentPage==0 && adjustDirty);
    click(findButton(adjustPanel,"Defaults"));
    click(findButton(adjustPanel,"Cancel"));
    advance();
    assert(writes==unsigned(cycle));
    click(findButton(technical,"Color Correction"));
    lv_slider_set_value(controls[2],cycle%11,LV_ANIM_OFF);
    lv_event_send(controls[2],LV_EVENT_VALUE_CHANGED,nullptr);
    click(findButton(adjustPanel,"Save"));
    if (cycle%2) lv_obj_del(setup); // parent released with pending panel callbacks
    else click(back);              // both analyzer and panel queued in one pass
    advance();
    if (cycle%2==0) lv_obj_del(setup);
    assert(Color::correction().brightness==80+5*(cycle%11));
    assert(writes==unsigned(cycle+1));
    assert(!screen && !timer && timerCount()==baseline);
  }

  // The wizard consumer can synchronously close its parent after receiving HEX.
  static lv_obj_t* wizard=panelBox(root);
  openColorScreen(wizard,[](const char* hex) {assert(strlen(hex)==6);lv_obj_del(wizard);});
  click(measureBtn); finishReading(red);
  click(useBtn); advance();
  assert(!screen && !timer && timerCount()==baseline);

  openColorFromHeader(header);
  click(measureBtn);
  finishReading(red);
  closeColorOverlay();
  advance();
  openColorSetup(root);
  click(findButton(technical,"Color Correction"));
  capture("LCD-korekcja-PL");
  const std::string savedHex=lv_label_get_text(adjustLabel);
  lv_slider_set_value(controls[2],0,LV_ANIM_OFF);
  lv_event_send(controls[2],LV_EVENT_VALUE_CHANGED,nullptr);
  assert(savedHex!=lv_label_get_text(adjustLabel));
  assert(Color::correction().brightness==115 && writes==30);
  click(findButton(adjustPanel,"Advanced color correction"));
  lv_obj_add_state(adjustEnable,LV_STATE_CHECKED);
  lv_event_send(adjustEnable,LV_EVENT_VALUE_CHANGED,nullptr);
  click(findButton(adjustPanel,"Save"));
  advance();
  assert(Color::colorProfile().detail.enabled && Color::correction().brightness==80 && writes==31);
  assert(Color::calibrated());
  click(findButton(technical,LV_SYMBOL_LEFT));
  advance();

  for (int cancelStage=0;cancelStage<3;++cancelStage) {
    openColorSetup(root);
    click(findButton(technical,"Optical Calibration"));
    const Optical::Channels* refs[]={&empty,&white};
    for (int stage=0;stage<cancelStage;++stage) {
      click(calCapture);
      finishReading(*refs[stage]);
    }
    assert(Color::calibrationStage(token)==cancelStage);
    click(calBack); advance();
    assert(!calPanel && Color::calibrated());
    click(findButton(technical,LV_SYMBOL_CLOSE)); advance();
    assert(!screen && !Color::calibrating());
  }

  testPlacement={7,16,6,"04A1B2C3"};
  g_lang=LANG_PL;
  openColorFromHeader(header);
  assert(lv_obj_has_state(useBtn,LV_STATE_DISABLED));
  click(measureBtn);finishReading(red);
  assert(!lv_obj_has_state(useBtn,LV_STATE_DISABLED));
  capture("LCD-przypisz-kolor-PL");
  auto nfcReview=[]() {
    click(useBtn); advance();
    assert(targetPanel);
    verifyLayout(targetPanel);
    click(findButton(targetPanel,"Recognized NFC spool")); advance();
  };
  click(useBtn); advance();
  capture("LCD-wybor-trybu-PL");
  cancelAssignment(); advance();
  nfcReview();
  assert(reviewPanel && approval==42 && colorWrites==0);
  verifyLayout(reviewPanel);
  capture("LCD-potwierdzenie-koloru-PL");
  click(findButton(reviewPanel,"Cancel")); advance();
  assert(!reviewPanel && !approval && !colorWrites);
  nfcReview();
  ++testPlacement.placement;
  advance();
  assert(!reviewPanel && !approval && !colorWrites);
  nfcReview();
  click(findButton(reviewPanel,"Save")); advance();
  assert(!reviewPanel && !approval && colorWrites==1);
  testPlacement={};
  click(useBtn); advance();
  assert(lv_obj_has_state(findButton(targetPanel,"Recognized NFC spool"),LV_STATE_DISABLED));
  click(findButton(targetPanel,"Choose spool from inventory")); advance();
  assert(targetPanel);
  verifyLayout(targetPanel);
  capture("LCD-magazyn-PL");
  click(findButton(targetPanel,"")); advance();
  assert(reviewPanel && approval==42 && target.inventorySpool==16);
  verifyLayout(reviewPanel);
  capture("LCD-potwierdzenie-magazyn-PL");
  click(findButton(reviewPanel,"Save")); advance();
  assert(colorWrites==2 && !reviewPanel);
  click(useBtn);
  click(findButton(targetPanel,"Choose spool from inventory"));
  closeColorOverlay(); advance();

  assert(Color::configure({},true));
  Color::tick();
  assert(!Color::calibrated());
  openColorFromHeader(header);
  assert(colorHeaderActive() && !lv_obj_has_state(measureBtn,LV_STATE_DISABLED));
  closeColorOverlay(); advance();

  openColorSetup(root);
  click(findButton(technical,"Optical Calibration"));
  const Optical::Channels* references[]={&empty,&white,&black};
  for (int i=0;i<3;++i) {
    char step[]="1/3";
    step[0]+=i;
    assert(!strcmp(lv_label_get_text(calStep),step));
    verifyLayout(calPanel);
    click(calCapture); finishReading(*references[i]);
  }
  advance();
  assert(Color::calibrated() && !strcmp(lv_label_get_text(calStatus),editionText("Optical calibration saved")));
  click(calBack); advance();
  click(findButton(technical,LV_SYMBOL_LEFT)); advance();
  assert(!screen && !timer && timerCount()==baseline);
  puts("PASS U1 plus 30 Settings and 30 analyzer EN/PL cycles, five tiles, geometry, sensor loss, calibration and wizard callback");
}
