#include "settings_screen.h"
#include "navigation.h"
#include "app/app_state.h"

#include <Arduino.h>
#include <lvgl.h>

#include "connection_screen.h"
#include "display_screen.h"
#include "hardware/sd_logger.h"
#include "lang.h"
#include "scale_menu.h"
#include "services/ota_state.h"
#include "system_screen.h"
#include "ui_common.h"
#include "update_badges.h"
#include "services/backend.h"
#include "services/user_options.h"
#include "theme.h"
#include "hardware/as7341.h"
#include "ui/color_screen.h"


void resetActivityTimer();
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
namespace {
lv_obj_t* analyzerEntry;
lv_obj_t* settingTiles[4];
bool analyzerShown;
void proCardStyle(lv_obj_t* card, uint32_t fill, uint32_t border) {
  uiSignatureTile(card,fill,border);
  lv_obj_set_style_bg_color(card,lv_color_hex(UI_COL_ROW_PRESSED),LV_STATE_PRESSED);
}
lv_obj_t* proLabel(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
  auto* label=lv_label_create(parent);
  lv_label_set_text(label,text);
  lv_obj_set_style_text_font(label,font,0);
  lv_obj_set_style_text_color(label,lv_color_hex(color),0);
  return label;
}
void proCardText(lv_obj_t* card, const char* title, const char* subtitle, int x, int width) {
  auto* name=proLabel(card,title,UI_FONT_TITLE,UI_COL_INK);
  auto* hint=proLabel(card,subtitle,UI_FONT_CAPTION,UI_COL_CAPTION);
  lv_obj_set_width(name,width);
  lv_obj_set_width(hint,width);
  lv_label_set_long_mode(name,LV_LABEL_LONG_WRAP);
  lv_label_set_long_mode(hint,LV_LABEL_LONG_WRAP);
  lv_obj_align(name,LV_ALIGN_LEFT_MID,x,-12);
  lv_obj_align(hint,LV_ALIGN_LEFT_MID,x,13);
}
void layoutProSettings(bool detected) {
  analyzerShown = detected;
  if (detected) lv_obj_clear_flag(analyzerEntry,LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(analyzerEntry,LV_OBJ_FLAG_HIDDEN);
  for (int i=0;i<4;++i) {
    lv_obj_set_y(settingTiles[i],i<2 ? 49 : detected ? 134 : 182);
    lv_obj_set_height(settingTiles[i],detected ? 77 : 125);
  }
}
}
void settingsColorTick() {
  if (!scr_settings || !analyzerEntry || lv_obj_has_flag(scr_settings,LV_OBJ_FLAG_HIDDEN)) return;
  const bool detected = Spectrum::reading().present;
  if (detected != analyzerShown) layoutProSettings(detected);
}
#endif

void buildSettingsScreen() {
  logSD("BUILD: SettingsScreen");
  if (sd_verbose) logSD("[verbose] buildSettingsScreen: start");
  releaseScreen(&scr_settings);
  scr_settings = buildOverlayScreen();

  lv_obj_t *title = lv_label_create(scr_settings);
  lv_label_set_text(title, T(STR_SETTINGS_TITLE));
  lv_obj_set_style_text_color(title, lv_color_hex(UI_COL_ACCENT), 0);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_ext_18, 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  lv_obj_set_style_text_color(title,lv_color_hex(UI_COL_INK),0);
  lv_obj_set_style_text_font(title,&lv_font_montserrat_ext_20,0);
  lv_obj_align(title,LV_ALIGN_TOP_LEFT,11,12);
  auto* mark=proLabel(scr_settings,"FHS PRO",UI_FONT_CAPTION,UI_COL_ACCENT);
  lv_obj_align(mark,LV_ALIGN_TOP_RIGHT,-59,16);
#endif

  lv_obj_t *btn_x = lv_btn_create(scr_settings);
  lv_obj_set_size(btn_x, 44, 44);
  lv_obj_align(btn_x, LV_ALIGN_TOP_RIGHT, -4, 2);
  lv_obj_set_style_bg_color(btn_x, lv_color_hex(UI_COL_BAD_BG), 0);
  lv_obj_set_style_bg_color(btn_x, lv_color_hex(UI_COL_BAD_BG_PRESSED), LV_STATE_PRESSED);
  lv_obj_set_style_radius(btn_x, 8, 0);
  lv_obj_set_style_shadow_width(btn_x, 0, 0);
  lv_obj_set_style_border_width(btn_x, 0, 0);
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  lv_obj_set_size(btn_x,42,38);
  lv_obj_align(btn_x,LV_ALIGN_TOP_RIGHT,-10,5);
  proCardStyle(btn_x,UI_COL_ROW,UI_COL_RULE);
#endif
  lv_obj_t *lbl_x = lv_label_create(btn_x);
  lv_label_set_text(lbl_x, LV_SYMBOL_CLOSE);
  lv_obj_set_style_text_color(lbl_x, lv_color_hex(UI_COL_BAD_TEXT), 0);
  lv_obj_set_style_text_font(lbl_x, &lv_font_montserrat_ext_18, 0);
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  lv_obj_set_style_text_color(lbl_x,lv_color_hex(UI_COL_INK),0);
#endif
  lv_obj_center(lbl_x);
  lv_obj_add_event_cb(btn_x, [](lv_event_t *e){ logSD("BTN: Close -> Main"); showMainScreen(); }, LV_EVENT_CLICKED, NULL);

#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  {
    auto* entry = analyzerEntry = lv_btn_create(scr_settings);
    lv_obj_set_size(entry,460,88);
    lv_obj_set_pos(entry,10,219);
    proCardStyle(entry,UI_COL_ACCENT_CHIP,UI_COL_LINE);
    proCardText(entry,editionText("Color Analyzer"),editionText("Calibration • Optics • Correction"),73,347);
    auto* spectrum=lv_obj_create(entry);
    lv_obj_remove_style_all(spectrum);
    lv_obj_clear_flag(spectrum,LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(spectrum,48,32);
    lv_obj_align(spectrum,LV_ALIGN_LEFT_MID,13,0);
    constexpr uint32_t colors[]={0x9E6AFF,0x656DFF,0x409FEA,0x28C88A,0x8CC943,0xF2BB3B,0xFE7352,0xE14457};
    constexpr int heights[]={10,16,20,28,32,25,17,11};
    for (int i=0;i<8;++i) {
      auto* band=lv_obj_create(spectrum);
      lv_obj_remove_style_all(band);
      lv_obj_clear_flag(band,LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_set_size(band,4,heights[i]);
      lv_obj_set_pos(band,6*i,32-heights[i]);
      lv_obj_set_style_radius(band,2,0);
      lv_obj_set_style_bg_color(band,lv_color_hex(colors[i]),0);
      lv_obj_set_style_bg_opa(band,LV_OPA_COVER,0);
    }
    lv_obj_add_event_cb(entry,[](lv_event_t*) { openColorSetup(scr_settings); },LV_EVENT_CLICKED,nullptr);
    lv_obj_add_event_cb(entry,[](lv_event_t* e) {
      if (lv_event_get_target(e)==analyzerEntry) analyzerEntry=nullptr;
    },LV_EVENT_DELETE,nullptr);
  }
#endif

#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  struct { const char* icon; const char* label; const char* sub; } tiles[] = {
    {LV_SYMBOL_WIFI,editionText("Connectivity"),"Wi-Fi • Spoolman"},
    {LV_SYMBOL_DRIVE,editionText("Spools & Scale"),
      editionText(g_scale_fitted ? "NFC • Drying • Calibration" : "NFC • Drying")},
    {LV_SYMBOL_IMAGE,editionText("Display"),editionText("Brightness • Sleep")},
    {LV_SYMBOL_SETTINGS,editionText("System"),editionText("Web • OTA • Language")},
  };
#else
  // Names the active backend, so it is copied through backendText first.
  char conn_sub[40];
#ifdef FILAMENT_HUB_U1
  snprintf(conn_sub, sizeof(conn_sub), "Wi-Fi | Spoolman");
#else
  backendText(T(STR_TILE_CONN_SUB), conn_sub, sizeof(conn_sub));
#endif
  struct { const char *icon; const char *label; const char *sub; uint32_t col; } tiles[] = {
    { LV_SYMBOL_WIFI,     T(STR_TILE_CONNECTION), conn_sub,                UI_COL_ROW },
    // Spools first: most rows behind this tile are about spools and tags, the
    // scale's own rows close the list. The label keeps "scale" even with none
    // fitted, because the switch that turns it back on lives in there; only
    // the subtitle stops naming calibration.
    { LV_SYMBOL_DRIVE,    T(STR_TILE_SCALE),
      T(g_scale_fitted ? STR_TILE_SCALE_SUB : STR_TILE_SCALE_SUB_OFF),         UI_COL_ROW },
    { LV_SYMBOL_IMAGE,    T(STR_TILE_DISPLAY),    T(STR_TILE_DISPLAY_SUB), UI_COL_ROW },
    { LV_SYMBOL_SETTINGS, T(STR_TILE_SYSTEM),     T(STR_TILE_SYSTEM_SUB),  UI_COL_ROW },
  };
  int tx[] = { 8, 242, 8, 242 };
  int ty[] = { 60, 60, 186, 186 };
#endif

  // Kept so the update dot can be anchored to it after the loop.
  lv_obj_t *tile_system = nullptr;

  for (int i = 0; i < 4; i++) {
    lv_obj_t *tile = lv_btn_create(scr_settings);
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
    settingTiles[i] = tile;
#endif
    if (i == 3) tile_system = tile;
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
    lv_obj_set_width(tile,226);
    lv_obj_set_x(tile,i%2 ? 244 : 10);
    proCardStyle(tile,UI_COL_ROW,UI_COL_RULE);
    auto* ico=proLabel(tile,tiles[i].icon,UI_FONT_ICON,UI_COL_ACCENT);
    lv_obj_align(ico,LV_ALIGN_LEFT_MID,12,0);
    proCardText(tile,tiles[i].label,tiles[i].sub,51,170);
#else
    lv_obj_set_size(tile, 226, 118);
    lv_obj_set_pos(tile, tx[i], ty[i]);
    lv_obj_set_style_bg_color(tile, lv_color_hex(tiles[i].col), 0);
    lv_obj_set_style_bg_color(tile, lv_color_hex(uiShade(tiles[i].col, UI_SHADE_PRESSED)), LV_STATE_PRESSED);
    lv_obj_set_style_radius(tile, 10, 0);
    lv_obj_set_style_shadow_width(tile, 0, 0);
    lv_obj_set_style_border_width(tile, 1, 0);
    lv_obj_set_style_border_color(tile, lv_color_hex(uiShade(tiles[i].col, UI_SHADE_BORDER)), 0);

    lv_obj_t *ico = lv_label_create(tile);
    lv_label_set_text(ico, tiles[i].icon);
    lv_obj_set_style_text_color(ico, lv_color_hex(UI_COL_ACCENT), 0);
    lv_obj_set_style_text_font(ico, &lv_font_montserrat_ext_24, 0);
    lv_obj_align(ico, LV_ALIGN_CENTER, 0, -30);

    lv_obj_t *lbl = lv_label_create(tile);
    lv_label_set_text(lbl, tiles[i].label);
    lv_obj_set_style_text_color(lbl, lv_color_hex(UI_COL_INK), 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_ext_18, 0);
#ifdef FILAMENT_HUB_U1
    fitLcdLabel(lbl, 206, true);
#endif
    lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *sub = lv_label_create(tile);
    lv_label_set_text(sub, tiles[i].sub);
    lv_obj_set_style_text_color(sub, lv_color_hex(UI_COL_CAPTION), 0);
    lv_obj_set_style_text_font(sub, &lv_font_montserrat_ext_12, 0);
#ifdef FILAMENT_HUB_U1
    fitLcdLabel(sub, 206, true, true);
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 27);
#else
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 22);
#endif
#endif

    lv_obj_add_event_cb(tile, [](lv_event_t *e) {
      intptr_t idx = (intptr_t)lv_event_get_user_data(e);
      switch (idx) {
        case 0:
          logSD("UI: Tile -> Connection");
          closeConnectionScreen();
          buildConnectionScreen();
          if (!scr_connection) buildConnectionScreen();
          hideAllOverlays();
          lv_obj_clear_flag(scr_connection, LV_OBJ_FLAG_HIDDEN);
          break;
        case 1:
          logSD("UI: Tile -> Scale");
          if (!scr_scale_sub) buildScaleSubScreen();
          if (!scr_scale_sub) buildScaleSubScreen();
          hideAllOverlays();
          lv_obj_clear_flag(scr_scale_sub, LV_OBJ_FLAG_HIDDEN);
          break;
        case 2:
          logSD("UI: Tile -> Display");
          if (!scr_display) buildDisplayScreen();
          hideAllOverlays();
          lv_obj_clear_flag(scr_display, LV_OBJ_FLAG_HIDDEN);
          break;
        case 3:
          logSD("UI: Tile -> System");
          if (!scr_system) buildSystemScreen();
          hideAllOverlays();
          lv_obj_clear_flag(scr_system, LV_OBJ_FLAG_HIDDEN);
          break;
      }
      resetActivityTimer();
    }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }

  lbl_system_badge = createUpdateBadge(tile_system);
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  layoutProSettings(Spectrum::reading().present);
#endif

  if (sd_verbose) logSD("[verbose] buildSettingsScreen: done");
}
