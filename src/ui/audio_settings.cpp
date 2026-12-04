#ifdef FHS_AUDIO_GUITION
#include "audio_settings.h"

#include <cstdio>
#include <cstring>
#include <lvgl.h>
#include "app/app_state.h"
#include "edition_text.h"
#include "ui/navigation.h"
#include "ui/ui_common.h"

namespace {
lv_obj_t* screen = nullptr;
lv_obj_t* switches[sizeof(audioToggles) / sizeof(audioToggles[0])]{};
lv_obj_t* slider = nullptr;
lv_obj_t* percent = nullptr;
lv_obj_t* message = nullptr;

void showVolume(int value) {
  char text[6];
  snprintf(text, sizeof(text), "%d%%", value);
  if (strcmp(lv_label_get_text(percent), text)) lv_label_set_text(percent, text);
}

void paint(const Audio::Settings& config) {
  for (unsigned i = 0; i < sizeof(switches) / sizeof(switches[0]); ++i) {
    const bool checked = config.*audioToggles[i].value;
    if (checked == lv_obj_has_state(switches[i], LV_STATE_CHECKED)) continue;
    if (checked) lv_obj_add_state(switches[i], LV_STATE_CHECKED);
    else lv_obj_clear_state(switches[i], LV_STATE_CHECKED);
  }
  if (!lv_obj_has_state(slider, LV_STATE_PRESSED)) {
    lv_slider_set_value(slider, config.volume, LV_ANIM_OFF);
    showVolume(config.volume);
  }
}

void saveAudioSettings(const Audio::Settings& config) {
  const bool ok = Audio::save(config);
  lv_label_set_text(message, ok ? "" : editionText("Could not save sound settings."));
  paint(Audio::settings());
}

lv_obj_t* label(lv_obj_t* parent, const char* text, int width, bool wrap = false) {
  auto* obj = lv_label_create(parent);
  lv_label_set_text(obj, editionText(text));
  lv_obj_set_style_text_font(obj, UI_FONT_SMALL, 0);
  lv_obj_set_style_text_color(obj, lv_color_hex(UI_COL_INK), 0);
  fitLcdLabel(obj, width, false, wrap);
  return obj;
}
}  // namespace

void showAudioScreen() {
  hideAllOverlays();
  screen = buildOverlayScreen();
  lv_obj_add_event_cb(screen, [](lv_event_t* event) {
    if (screen == lv_event_get_target(event)) screen = nullptr;
  }, LV_EVENT_DELETE, nullptr);
  buildSubHeader(screen, editionText("Sound"), [](lv_event_t*) {
    hideAllOverlays();
    if (scr_system) lv_obj_clear_flag(scr_system, LV_OBJ_FLAG_HIDDEN);
  });
  for (unsigned i = 0; i < sizeof(switches) / sizeof(switches[0]); ++i) {
    const auto& option = audioToggles[i];
    auto* tile = lv_obj_create(screen);
    lv_obj_set_size(tile, 222, 48);
    lv_obj_set_pos(tile, 12 + (i % 2) * 234, 57 + (i / 2) * 55);
    lv_obj_set_style_pad_all(tile, 0, 0);
    lv_obj_set_style_bg_color(tile, lv_color_hex(UI_COL_ROW), 0);
    lv_obj_set_style_border_color(tile, lv_color_hex(UI_COL_RULE), 0);
    lv_obj_set_style_border_width(tile, 1, 0);
    lv_obj_set_style_radius(tile, 8, 0);
    lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    auto* caption = label(tile, option.label, 148, true);
    lv_obj_align(caption, LV_ALIGN_LEFT_MID, 8, 0);
    auto* control = switches[i] = lv_switch_create(tile);
    lv_obj_set_size(control, 44, 24);
    lv_obj_align(control, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_set_ext_click_area(control, 8);
    lv_obj_set_style_bg_color(control, lv_color_hex(UI_COL_LINE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(control, lv_color_hex(UI_COL_ACCENT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(control, [](lv_event_t* event) {
      const auto* option = static_cast<const AudioToggle*>(lv_event_get_user_data(event));
      auto config = Audio::settings();
      config.*(option->value) = lv_obj_has_state(lv_event_get_target(event), LV_STATE_CHECKED);
      saveAudioSettings(config);
    }, LV_EVENT_VALUE_CHANGED, const_cast<AudioToggle*>(&option));
  }
  lv_obj_set_pos(label(screen, "Volume", 92), 14, 230);
  slider = lv_slider_create(screen);
  lv_obj_set_size(slider, 268, 10);
  lv_obj_set_pos(slider, 112, 233);
  lv_obj_set_ext_click_area(slider, 10);
  lv_slider_set_range(slider, 0, 100);
  lv_obj_set_style_bg_color(slider, lv_color_hex(UI_COL_LINE), LV_PART_MAIN);
  lv_obj_set_style_bg_color(slider, lv_color_hex(UI_COL_ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(slider, lv_color_hex(UI_COL_ACCENT), LV_PART_KNOB);
  percent = label(screen, "", 68);
  lv_obj_set_pos(percent, 398, 230);
  lv_obj_add_event_cb(slider, [](lv_event_t* event) {
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_VALUE_CHANGED) {
      showVolume(lv_slider_get_value(lv_event_get_target(event)));
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
      auto config = Audio::settings();
      config.volume = lv_slider_get_value(lv_event_get_target(event));
      saveAudioSettings(config);
    }
  }, LV_EVENT_ALL, nullptr);

  auto* test = padButton(screen, 12, 263, 210, 44, UI_COL_ROW, UI_COL_ROW_PRESS_FILL);
  padLabel(test, editionText("Test sound"), UI_COL_INK, UI_FONT_BODY);
  message = label(screen, "", 232);
  lv_obj_set_pos(message, 236, 276);
  lv_obj_add_event_cb(test, [](lv_event_t*) {
    const auto config = Audio::settings();
    const char* text = !config.enabled || !config.volume ? "Enable sound and turn it up." :
                       Audio::play(Audio::Event::Test) ? "" : "Sound unavailable.";
    lv_label_set_text(message, editionText(text));
  }, LV_EVENT_CLICKED, nullptr);

  paint(Audio::settings());
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_HIDDEN);
}

void closeAudioScreen() { releaseScreen(&screen); }

void audioScreenTick() {
  // Most passes do nothing. Refresh changes saved in the WebPanel without
  // moving the slider under the operator's finger.
  if (screen) paint(Audio::settings());
}
#endif
