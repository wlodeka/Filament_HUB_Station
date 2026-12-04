#include "ui_common.h"
#include "navigation.h"
#include "hardware/sd_logger.h"

void addBackButton(lv_obj_t *parent, lv_event_cb_t cb) {
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_set_size(btn, 44, 44);
  lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 4, 2);
  lv_obj_set_style_bg_color(btn, lv_color_hex(UI_COL_SURFACE), 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(UI_COL_PRESS_FILL), LV_STATE_PRESSED);
  lv_obj_set_style_radius(btn, 8, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_border_width(btn, 0, 0);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *lbl = lv_label_create(btn);
  lv_label_set_text(lbl, LV_SYMBOL_LEFT);
  lv_obj_set_style_text_font(lbl, &lv_font_montserrat_ext_18, 0);
  lv_obj_set_style_text_color(lbl, lv_color_hex(UI_COL_ACCENT), 0);
  lv_obj_center(lbl);
}

void addCloseButton(lv_obj_t *parent, lv_event_cb_t close_cb) {
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_set_size(btn, 44, 44);
  lv_obj_align(btn, LV_ALIGN_TOP_RIGHT, -4, 2);
  lv_obj_set_style_bg_color(btn, lv_color_hex(UI_COL_BAD_BG), 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(UI_COL_BAD_BG_PRESSED), LV_STATE_PRESSED);
  lv_obj_set_style_radius(btn, 8, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_border_width(btn, 0, 0);
  if (!close_cb) close_cb=[](lv_event_t*) { logSD("BTN: Close -> Main"); showMainScreen(); };
  lv_obj_add_event_cb(btn, close_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *lbl = lv_label_create(btn);
  lv_label_set_text(lbl, LV_SYMBOL_CLOSE);
  lv_obj_set_style_text_font(lbl, &lv_font_montserrat_ext_18, 0);
  lv_obj_set_style_text_color(lbl, lv_color_hex(UI_COL_BAD_TEXT), 0);
  lv_obj_center(lbl);
}

void buildSubHeader(lv_obj_t *parent, const char *title,
                    lv_event_cb_t back_cb, const char *back_hint, lv_event_cb_t close_cb) {
  (void)back_hint;
#if FHS_SIGNATURE_ENABLED
  uiSignaturePlate(parent,6,3,468,49,UI_COL_SURFACE,UI_COL_RULE);
#endif
  addBackButton(parent, back_cb);

  lv_obj_t *lbl_title = lv_label_create(parent);
  lv_label_set_text(lbl_title, title);
  lv_obj_set_style_text_color(lbl_title, lv_color_hex(UI_COL_ACCENT), 0);
  lv_obj_set_style_text_font(lbl_title, &lv_font_montserrat_ext_18, 0);
#if FHS_SIGNATURE_ENABLED
  lv_point_t bounds{};
  lv_txt_get_size(&bounds,title,UI_FONT_TITLE,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
  const bool wrap=bounds.x>298;
  lv_obj_set_style_text_font(lbl_title,wrap?UI_FONT_BODY:UI_FONT_TITLE,0);
  lv_obj_set_style_text_color(lbl_title,lv_color_hex(UI_COL_INK),0);
  lv_obj_set_style_text_align(lbl_title,LV_TEXT_ALIGN_CENTER,0);
  lv_obj_set_width(lbl_title,298);
  lv_label_set_long_mode(lbl_title,LV_LABEL_LONG_WRAP);
  lv_obj_align(lbl_title,LV_ALIGN_TOP_MID,0,wrap?4:13);
#elif defined(FILAMENT_HUB_U1)
  // Leave space for back, close and the optional help button.
  fitLcdLabel(lbl_title, 298, true);
#endif
#if !FHS_SIGNATURE_ENABLED
  lv_obj_align(lbl_title, LV_ALIGN_TOP_MID, 0, 12);
#endif

  addCloseButton(parent,close_cb);
}
