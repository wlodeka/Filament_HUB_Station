#ifdef FILAMENT_HUB_U1
#include "edition_spools_view.h"
#include "edition_text.h"
#include <lvgl.h>

#include "app/app_state.h"
#include "app/app_loop.h"
#include "services/edition_spools.h"
#include "services/spool_cache.h"
#include "services/tag_uid.h"
#include "ui/main_screen_helpers.h"
#include "ui/spool_flow.h"
#include "ui/spool_flow_internal.h"
#include "ui/ui_common.h"
#include "ui/theme.h"
#include "hardware/as7341.h"
#include "ui/color_screen.h"

namespace {
lv_obj_t *panel, *fields, *keyboard, *message, *list;
lv_obj_t *inputs[10], *rows[10], *title, *nextButton, *vendorButton, *summary, *pageLabel;
lv_obj_t* selectedRow;
lv_obj_t* vendorPicker;
#ifdef SPOOLMANSCALE_GUITION
lv_obj_t* colorButton;
uint32_t colorPlacement;
#endif
unsigned step;
bool loadingVendors;
bool reviewing;
uint32_t jobId, offset;
unsigned halfPage;
JsonDocument filamentPage;
bool manual, listing, closeRequested;
bool hasMore;
int selected;
char uid[24], tray[48];
struct ListedFilament { int id; float weight; float tare; };
ListedFilament listed[6];
const char* const keys[] = {"vendor", "name", "material", "color", "diameter", "density", "weight", "tare", "nozzle", "bed"};
const char* const labels[] = {"Manufacturer", "Filament name", "Material", "Color (RRGGBB)",
                              "Diameter (mm)", "Density (g/cm3)", "Filament weight (g)", "Empty spool (g)",
                              "Nozzle °C (optional)", "Bed °C (optional)"};
const unsigned fieldStep[] = {0, 0, 0, 1, 1, 1, 2, 2, 1, 1};
const unsigned fieldSlot[] = {0, 1, 2, 0, 1, 2, 0, 1, 3, 4};
constexpr int formHeight = 212;
constexpr int visibleFilaments = 3;
constexpr int fetchSize = 6;
constexpr int listHeight = 116;
constexpr int massRowY = 117;
constexpr int listFormHeight = 179;
void drawFilaments();
constexpr int keyboardHeight = 160;

void say(const char* text) {
  if (panel) lv_label_set_text(message, text);
  else statusMessageShow(text, UI_COL_INK);
}

void rememberTag() {
  snprintf(uid, sizeof(uid), "%s", g_tag.uid_str);
  snprintf(tray, sizeof(tray), "%s", g_tag.tray_uuid);
}

String tagOperationKey() {
  char normalized[33];
  tagUidNormalize(strlen(tray) == 32 ? tray : uid, normalized, sizeof(normalized));
  return String("tag-") + normalized;
}

void loadPage() {
  selected = 0;
  selectedRow = nullptr;
  filamentPage.clear();
  hasMore = false;
  lv_obj_clean(list);
  lv_obj_scroll_to_y(fields, 0, LV_ANIM_OFF);
  lv_label_set_text_fmt(pageLabel, editionText("Page %u"), unsigned(offset / visibleFilaments + halfPage + 1));
  EditionSpoolRequest request;
  request.action = EditionSpoolAction::List;
  request.offset = offset;
  jobId = editionStartSpoolJob(request);
  listing = jobId != 0;
  say(listing ? editionText("Loading filaments...") : editionText("Spoolman busy or offline. Use Reload."));
}

void colors(lv_obj_t* obj, uint32_t background, uint32_t ink, lv_style_selector_t part = 0) {
  lv_obj_set_style_bg_color(obj, lv_color_hex(background), part);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, part);
  lv_obj_set_style_text_color(obj, lv_color_hex(ink), part);
}

lv_obj_t* button(lv_obj_t* root, const char* text, lv_event_cb_t cb, void* data = nullptr) {
  auto* btn = lv_btn_create(root);
  lv_obj_set_height(btn, 36);
#if FHS_SIGNATURE_ENABLED
  uiSignatureTile(btn,UI_COL_ROW,UI_COL_RULE);
  lv_obj_set_style_pad_hor(btn,12,0);
#endif
  colors(btn, UI_COL_ROW, UI_COL_INK);
  colors(btn, UI_COL_ROW_PRESS_FILL, UI_COL_INK, LV_STATE_PRESSED);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, data);
  auto* label = lv_label_create(btn);
  lv_label_set_text(label, text);
  lv_obj_center(label);
  return btn;
}

void editField(unsigned i) {
  auto* row = rows[i] = lv_obj_create(fields);
  lv_obj_remove_style_all(row);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(row, 218, 58);
  if (manual) lv_obj_set_pos(row, 4 + (fieldSlot[i] % 2) * 228, 4 + (fieldSlot[i] / 2) * 65);
  else lv_obj_set_pos(row, 4 + (i - 6) * 228, massRowY);
  auto* label = lv_label_create(row);
  lv_obj_set_style_text_color(label, lv_color_hex(UI_COL_INK), 0);
  lv_label_set_text(label, editionText(labels[i]));
  auto* input = inputs[i] = lv_textarea_create(row);
  lv_obj_set_width(input, lv_pct(100));
  lv_obj_set_height(input, 36);
  lv_obj_set_y(input, 19);
  colors(input, UI_COL_GROUND, UI_COL_INK);
  lv_obj_set_style_border_color(input, lv_color_hex(UI_COL_LINE), 0);
  lv_textarea_set_one_line(input, true);
  lv_textarea_set_max_length(input, i == 3 ? 6 : (i >= 4 ? 10 : (i == 2 ? 32 : 64)));
  const char* defaults[] = {"", "", "PLA", "808080", "1.75", "1.24", "1000", "", "", ""};
  lv_textarea_set_text(input, defaults[i]);
  lv_obj_add_event_cb(input, [](lv_event_t* e) {
    auto* target = lv_event_get_target(e);
    lv_keyboard_set_mode(keyboard, (intptr_t)lv_event_get_user_data(e) >= 4 ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(keyboard, target);
    lv_obj_clear_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(fields, manual ? 114 : 70);
    lv_obj_scroll_to_view(target, LV_ANIM_OFF);
  }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
}

bool readForm(EditionSpoolRequest& request, unsigned through) {
  JsonDocument doc;
  doc["key"] = tagOperationKey();
  doc["filament_id"] = selected;
  if (manual && through < 2) { doc["weight"] = 1; doc["tare"] = 0; }
  if (manual && through < 1) { doc["color"] = "808080"; doc["diameter"] = 1.75; doc["density"] = 1.24; }
  for (unsigned i = manual ? 0 : 6; i < (manual ? 10 : 8); ++i) {
    if (manual && fieldStep[i] > through) continue;
    const char* value = lv_textarea_get_text(inputs[i]);
    if (i < 4) doc[keys[i]] = value;
    else {
      if (i >= 8 && !*value) continue;
      char* end;
      if (i >= 8) {
        const long n = strtol(value, &end, 10);
        if (end == value || *end || n < 0 || n > 500) return false;
        doc[keys[i]] = n;
      } else {
        const float n = strtof(value, &end);
        if (end == value || *end) return false;
        doc[keys[i]] = n;
      }
    }
  }
  return editionReadSpoolRequest(doc.as<JsonObjectConst>(), request);
}

void showStep() {
  if (vendorPicker) { lv_obj_del(vendorPicker); vendorPicker = nullptr; }
  reviewing = false;
  lv_label_set_text_fmt(title, editionText("New filament & spool   %u / 3"), step + 1);
  lv_label_set_text(lv_obj_get_child(nextButton, 0), step == 2 ? editionText("Review") : editionText("Next"));
  for (unsigned i = 0; i < 10; ++i) {
    if (fieldStep[i] == step) lv_obj_clear_flag(rows[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(rows[i], LV_OBJ_FLAG_HIDDEN);
  }
  lv_obj_add_flag(summary, LV_OBJ_FLAG_HIDDEN);
#ifdef SPOOLMANSCALE_GUITION
  if (colorButton) {
    if (step == 1 && Spectrum::reading().present) lv_obj_clear_flag(colorButton, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(colorButton, LV_OBJ_FLAG_HIDDEN);
  }
#endif
  if (step == 0) lv_obj_clear_flag(vendorButton, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(vendorButton, LV_OBJ_FLAG_HIDDEN);
  lv_obj_scroll_to_y(fields, 0, LV_ANIM_OFF);
  say("");
}

void submit(lv_event_t*) {
  if (jobId) return;
  if (!tag_present || strcmp(uid, g_tag.uid_str)) { say(editionText("Place the original tag on the reader.")); return; }
  if (!manual && !selected) { say(editionText("Choose a filament first.")); return; }
  EditionSpoolRequest request;
  if (!readForm(request, 2)) { say(editionText("Check the required fields and values.")); return; }
  jobId = editionStartSpoolJob(request);
  listing = false;
  say(jobId ? editionText("Creating spool...") : editionText("Spoolman busy or offline."));
}
void drawFilaments() {
  selected = 0;
  selectedRow = nullptr;
  lv_obj_scroll_to_y(fields, 0, LV_ANIM_OFF);
  lv_label_set_text_fmt(pageLabel, editionText("Page %u"), unsigned(offset / visibleFilaments + halfPage + 1));
  lv_obj_clean(list);
  size_t count = 0;
  size_t index = 0;
  for (auto row : filamentPage["filaments"].as<JsonArrayConst>()) {
    if (index++ < halfPage * visibleFilaments) continue;
    if (count >= visibleFilaments) break;
    if (count == sizeof(listed) / sizeof(listed[0])) break;
    auto& entry = listed[count++];
    entry = {row["id"] | 0, row["weight"] | 0.0f, row["spool_weight"] | 0.0f};
    char title[105];
    snprintf(title, sizeof(title), "#%d %s %s", entry.id, row["vendor"]["name"] | "", row["name"] | "");
    auto* item = button(list, title, [](lv_event_t* e) {
      const auto& entry = *static_cast<const ListedFilament*>(lv_event_get_user_data(e));
      selected = entry.id;
      if (selectedRow) colors(selectedRow, UI_COL_ROW, UI_COL_INK);
      selectedRow = lv_event_get_target(e);
      colors(selectedRow, UI_COL_ACCENT, UI_COL_ON_ACCENT);
      char weight[12], tare[12]{};
      snprintf(weight, sizeof(weight), "%.1f", entry.weight > 0 ? entry.weight : 1000.0f);
      if (entry.tare > 0) snprintf(tare, sizeof(tare), "%.1f", entry.tare);
      lv_textarea_set_text(inputs[6], weight);
      lv_textarea_set_text(inputs[7], tare);
      char text[48]; snprintf(text, sizeof(text), editionText("Selected filament #%d"), selected); say(text);
    }, &entry);
    lv_obj_set_width(item, lv_pct(100));
    auto* caption = lv_obj_get_child(item, 0);
    fitLcdLabel(caption, 380);
    lv_obj_align(caption, LV_ALIGN_LEFT_MID, 22, 0);
    auto* color = lv_obj_create(item);
    lv_obj_remove_style_all(color);
    lv_obj_clear_flag(color, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(color, 14, 14);
    lv_obj_align(color, LV_ALIGN_LEFT_MID, 0, 0);
    const char* hex = row["color_hex"] | "";
    lv_obj_set_style_bg_color(color, lv_color_hex(strlen(hex) == 6 ? strtoul(hex, nullptr, 16) : UI_COL_SWATCH_NONE), 0);
    lv_obj_set_style_bg_opa(color, LV_OPA_COVER, 0);
  }
  say(count ? editionText("Select an existing filament.") : editionText("No filaments on this page."));
}
} // namespace

void editionOpenSpoolForm(bool newFilament) {
  if (panel || jobId || !tag_present || !g_tag.uid_str[0]) return;
  rememberTag();
  manual = newFilament; offset = 0; halfPage = 0; filamentPage.clear(); selected = 0; hasMore = false;
  panel = lv_obj_create(lv_scr_act());
  lv_obj_add_event_cb(panel, [](lv_event_t*) {
    panel = nullptr;
    filamentPage.clear();
    vendorPicker = nullptr;
#ifdef SPOOLMANSCALE_GUITION
    colorButton = nullptr;
#endif
    closeRequested = false;
    jobId = 0;
  }, LV_EVENT_DELETE, nullptr);
  lv_obj_set_size(panel, 480, 320);
  lv_obj_set_style_bg_color(panel, lv_color_hex(UI_COL_GROUND), 0);
  lv_obj_set_style_pad_all(panel, 0, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
#if FHS_SIGNATURE_ENABLED
  lv_obj_set_style_border_width(panel,0,0);
  lv_obj_set_style_radius(panel,0,0);
  uiSignaturePlate(panel,6,3,468,35,UI_COL_SURFACE,UI_COL_RULE);
#endif
  step = 0; loadingVendors = false; selectedRow = nullptr;
  title = lv_label_create(panel);
  lv_obj_set_style_text_color(title, lv_color_hex(UI_COL_INK), 0);
  lv_label_set_text(title, manual ? editionText("New filament & spool") : editionText("New spool"));
  fitLcdLabel(title, 458);
  lv_obj_set_pos(title, 10, 8);
  fields = lv_obj_create(panel);
  lv_obj_set_pos(fields, 8, manual ? 35 : 80);
  lv_obj_set_size(fields, 464, manual ? formHeight : listFormHeight);
  colors(fields, UI_COL_GROUND, UI_COL_INK);
  lv_obj_set_style_pad_all(fields, 4, 0);
  lv_obj_set_style_border_width(fields, 0, 0);
  if (!manual) {
    auto* navigation = lv_obj_create(panel);
    lv_obj_set_pos(navigation, 8, 35);
    lv_obj_set_size(navigation, 464, 45);
    colors(navigation, UI_COL_GROUND, UI_COL_INK);
    lv_obj_set_style_border_width(navigation, 0, 0);
    lv_obj_clear_flag(navigation, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(navigation, 4, 0);
    lv_obj_set_flex_flow(navigation, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(navigation, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    button(navigation, editionText("Prev"), [](lv_event_t*) {
      if (jobId) return;
      if (halfPage) { halfPage = 0; drawFilaments(); }
      else if (offset >= fetchSize) { offset -= fetchSize; halfPage = 1; loadPage(); }
    });
    button(navigation, editionText("Reload"), [](lv_event_t*) { if (!jobId) loadPage(); });
    button(navigation, editionText("Next"), [](lv_event_t*) {
      if (jobId) return;
      if (!halfPage && filamentPage["filaments"].size() > visibleFilaments) { halfPage = 1; drawFilaments(); }
      else if (hasMore) { offset += fetchSize; halfPage = 0; loadPage(); }
    });
    pageLabel = lv_label_create(navigation);
    list = lv_obj_create(fields);
    lv_obj_set_size(list, lv_pct(100), listHeight);
    lv_obj_set_style_pad_row(list, 2, 0);
    lv_obj_clear_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    colors(list, UI_COL_GROUND, UI_COL_INK);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  }
  for (unsigned i = manual ? 0 : 6; i < (manual ? 10 : 8); ++i) editField(i);
  if (manual) {
    vendorButton = button(fields, editionText("Choose manufacturer"), [](lv_event_t*) {
      if (jobId) return;
      EditionSpoolRequest request;
      request.action = EditionSpoolAction::Vendors;
      jobId = editionStartSpoolJob(request);
      loadingVendors = jobId != 0;
      say(loadingVendors ? editionText("Loading manufacturers...") : editionText("Spoolman busy or offline."));
    });
    lv_obj_set_pos(vendorButton, 232, 88);
    summary = lv_label_create(fields);
    lv_obj_set_pos(summary, 4, 4);
    lv_obj_set_width(summary, 440);
    lv_obj_set_style_text_color(summary, lv_color_hex(UI_COL_INK), 0);
  }
  message = lv_label_create(panel);
  fitLcdLabel(message, 458);
  lv_obj_set_style_text_color(message, lv_color_hex(UI_COL_INK), 0);
  lv_obj_set_pos(message, 10, manual ? 253 : 259);
  auto* actions = lv_obj_create(panel);
  lv_obj_set_pos(actions, 8, 276);
  lv_obj_set_size(actions, 464, 44);
  lv_obj_set_style_pad_all(actions, 1, 0);
  colors(actions, UI_COL_GROUND, UI_COL_INK);
  lv_obj_set_style_border_width(actions, 0, 0);
  lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
  button(actions, editionText("Back"), [](lv_event_t*) {
    if (jobId) return;
    if (manual && reviewing) showStep();
    else if (manual && step) { --step; showStep(); }
    else closeRequested = true;
  });
  nextButton = button(actions, editionText("Create & link"), [](lv_event_t* event) {
    if (jobId) return;
    if (!manual || reviewing) { submit(event); return; }
    EditionSpoolRequest request;
    if (!readForm(request, step)) { say(editionText("Check the required fields and values.")); return; }
    if (step < 2) { ++step; showStep(); return; }
    reviewing = true;
    for (auto* row : rows) lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
    char nozzle[12] = "-", bed[12] = "-";
    if (request.nozzle >= 0) snprintf(nozzle, sizeof(nozzle), "%d", request.nozzle);
    if (request.bed >= 0) snprintf(bed, sizeof(bed), "%d", request.bed);
    char details[320];
    snprintf(details, sizeof(details), editionText("%s / %s\n%s / #%s\n%.2f mm / %.2f g/cm3\nNozzle: %s °C / Bed: %s °C\nFilament: %.1f g / Empty spool: %.1f g"),
      request.vendor, request.name, request.material, request.color, request.diameter, request.density,
      nozzle, bed, request.weight, request.tare);
    lv_label_set_text(summary, details);
    lv_obj_clear_flag(summary, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(lv_obj_get_child(nextButton, 0), editionText("Create & link"));
    say("");
  });
  colors(nextButton, UI_COL_ACCENT, UI_COL_ON_ACCENT);
#ifdef SPOOLMANSCALE_GUITION
  if (manual) colorButton = button(actions, editionText("Measure color"), [](lv_event_t*) {
    if (!jobId && step == 1 && !reviewing && currentScaleTag() && !strcmp(uid,g_tag.uid_str)) {
      colorPlacement = editionColorContext().placement;
      openColorScreen(panel, [](const char* hex) {
        if (!panel || step != 1 || reviewing) return;
        if (!currentScaleTag() || strcmp(uid,g_tag.uid_str) ||
            (colorPlacement && colorPlacement != editionColorContext().placement)) {
          say(editionText("The NFC tag changed. Color was not applied."));
          return;
        }
        lv_textarea_set_text(inputs[3], hex);
      });
    } else say(editionText("Place the original tag on the reader."));
  });
#endif
  keyboard = lv_keyboard_create(panel);
  lv_obj_set_height(keyboard, keyboardHeight);
  lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
  colors(keyboard, UI_COL_GROUND, UI_COL_INK);
  colors(keyboard, UI_COL_ROW, UI_COL_INK, LV_PART_ITEMS);
  colors(keyboard, UI_COL_ACCENT, UI_COL_ON_ACCENT, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(keyboard, [](lv_event_t*) {
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(fields, manual ? formHeight : listFormHeight);
  }, LV_EVENT_READY, nullptr);
  lv_obj_add_event_cb(keyboard, [](lv_event_t*) {
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(fields, manual ? formHeight : listFormHeight);
  }, LV_EVENT_CANCEL, nullptr);
  if (manual) showStep();
  else loadPage();
}

void editionCopySpool(int filament, float initial, float tare, float remaining) {
  if (panel || jobId || !tag_present || !g_tag.uid_str[0] || filament <= 0 || initial <= 0) return;
  rememberTag();
  EditionSpoolRequest request;
  request.filament = filament;
  request.weight = initial;
  request.tare = max(0.0f, tare);
  request.remaining = remaining;
  snprintf(request.key, sizeof(request.key), "%s", tagOperationKey().c_str());
  listing = false;
  jobId = editionStartSpoolJob(request);
  say(jobId ? editionText("Copying spool...") : editionText("Spoolman busy or offline."));
}

void editionSpoolUiTick() {
  if (panel && closeRequested) { lv_obj_del(panel); return; }
  const char* reply = editionSpoolResult(jobId);
  if (!reply) return;
  jobId = 0;
  JsonDocument doc;
  if (deserializeJson(doc, reply)) { say(editionText("Invalid response. Check Spoolman.")); return; }
  if (loadingVendors) {
    loadingVendors = false;
    if (!(doc["ok"] | false)) { say(editionText(doc["message"] | "Manufacturer list unavailable.")); return; }
    String options(editionText("Choose manufacturer"));
    for (auto item : doc["vendors"].as<JsonArrayConst>()) {
      const char* name = item.as<const char*>();
      if (!name || strchr(name, '\n')) continue;
      options += '\n'; options += name;
    }
    if (vendorPicker) lv_obj_del(vendorPicker);
    auto* picker = vendorPicker = lv_dropdown_create(fields);
    lv_obj_align_to(picker, vendorButton, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 2);
    lv_obj_set_width(picker, 216);
    colors(picker, UI_COL_ROW, UI_COL_INK);
    lv_dropdown_set_options(picker, options.c_str());
    colors(lv_dropdown_get_list(picker), UI_COL_GROUND, UI_COL_INK);
    lv_obj_add_event_cb(picker, [](lv_event_t* event) {
      auto* dropdown = lv_event_get_target(event);
      if (lv_dropdown_get_selected(dropdown)) {
        char name[65]; lv_dropdown_get_selected_str(dropdown, name, sizeof(name));
        lv_textarea_set_text(inputs[0], name);
      }
      lv_obj_add_flag(dropdown, LV_OBJ_FLAG_HIDDEN);
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_dropdown_open(picker);
    say("");
    return;
  }
  if (!(doc["ok"] | false)) { say(editionText(doc["message"] | "Check Spoolman.")); return; }
  if (listing) {
    filamentPage = std::move(doc);
    hasMore = filamentPage["more"] | false;
    if (halfPage && filamentPage["filaments"].size() <= visibleFilaments) halfPage = 0;
    drawFilaments();
    return;
  }
  const int id = doc["spool_id"] | 0;
  if (id <= 0) { say(editionText("Spool ID unavailable. Check Spoolman.")); return; }
  spoolCacheForget("spool created by Edition");
  const bool bambu = strlen(tray) == 32;
  if (tag_present && strcmp(uid, g_tag.uid_str) == 0 &&
      (bambu ? strcmp(tray, g_tag.tray_uuid) == 0 : link_tag_uid[0])) {
    if (!bambu) snprintf(link_tag_uid, sizeof(link_tag_uid), "%s", uid);
    closeRequested = panel != nullptr;
    finishCopyFlow(id, tray);
    return;
  }
  char text[64]; snprintf(text, sizeof(text), editionText("Spool #%d saved. Link by ID."), id); say(text);
}
#endif
