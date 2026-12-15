#include "services/product_edition.h"
#include "edition_text.h"
#include "u1_view.h"

#include <Arduino.h>
#include <string.h>

#include "app_config.h"
#include "app/app_state.h"
#include "app/id_spool.h"
#include "services/backend.h"
#include "hardware/audio_feedback.h"
#include "hardware/as7341.h"
#include "ui/color_screen.h"
#include "services/u1_service.h"
#include "ui/navigation.h"
#include "ui/spoolman_lookup.h"
#include "ui/spool_id_pad.h"
#include "ui/theme.h"
#include "ui/ui_common.h"

namespace {

struct Tile {
  lv_obj_t* root;
  lv_obj_t* heading;
  lv_obj_t* swatch;
  lv_obj_t* name;
  lv_obj_t* detail;
  lv_obj_t* weight;
  lv_obj_t* assign;
  bool stock = false;
  char fullName[sizeof(U1::Channel::name) + 10]{};
};

lv_obj_t* entry = nullptr;
lv_obj_t* headerTitle = nullptr;
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
lv_obj_t* colorEntry = nullptr;
bool colorTabActive = false;
#endif
lv_obj_t* root = nullptr;
lv_obj_t* status = nullptr;
lv_obj_t* candidate = nullptr;
lv_obj_t* assignment = nullptr;
Tile tiles[U1::channelCount]{};
constexpr int navWidth = 112;
#ifdef FILAMENT_HUB_U1
constexpr int headerHeight = 26;
constexpr int stationWidth = 166;
constexpr int tabHeight = 24;
constexpr int tileTop = 48;
void paintTabs(bool u1) {
  lv_obj_set_style_bg_opa(headerTitle, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(headerTitle, lv_color_hex(u1 ? UI_COL_CHIP : UI_COL_ACCENT), 0);
  lv_obj_set_style_text_color(headerTitle, lv_color_hex(u1 ? UI_COL_INK : UI_COL_ON_ACCENT), 0);
  lv_obj_set_style_bg_color(entry, lv_color_hex(u1 ? UI_COL_ACCENT : UI_COL_CHIP), 0);
  lv_obj_set_style_border_color(headerTitle, lv_color_hex(u1 ? UI_COL_RULE : UI_COL_ACCENT), 0);
  lv_obj_set_style_border_color(entry, lv_color_hex(u1 ? UI_COL_ACCENT : UI_COL_RULE), 0);
  lv_obj_set_style_text_color(lv_obj_get_child(entry, 0), lv_color_hex(u1 ? UI_COL_ON_ACCENT : UI_COL_INK), 0);
}
#else
constexpr int tileTop = 63;
#endif

void put(lv_obj_t* label, const char* text) {
  if (strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, uint32_t background,
              uint32_t border, int radius) {
  auto* obj = lv_obj_create(parent);
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, w, h);
  lv_obj_set_style_bg_color(obj, lv_color_hex(background), 0);
  lv_obj_set_style_border_color(obj, lv_color_hex(border), 0);
  lv_obj_set_style_border_width(obj, !!radius, 0);
  lv_obj_set_style_radius(obj, radius, 0);
  lv_obj_set_style_pad_all(obj, 0, 0);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  return obj;
}

lv_obj_t* label(lv_obj_t* parent, int x, int y, int width, const lv_font_t* font,
                uint32_t color, const char* text = "") {
  auto* obj = lv_label_create(parent);
  lv_obj_set_pos(obj, x, y);
  if (width) {
    lv_obj_set_width(obj, width);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
  }
  lv_obj_set_style_text_font(obj, font, 0);
  lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
  lv_label_set_text(obj, text);
#if FHS_SIGNATURE_ENABLED
  if (width) lv_obj_set_height(obj,lv_font_get_line_height(font));
#elif defined(FILAMENT_HUB_U1)
  if (width) fitLcdLabel(obj, width);
#endif
  return obj;
}

lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* title,
                 bool enabled) {
  auto* obj = box(parent, x, y, w, h, enabled ? UI_COL_ACCENT : UI_COL_CHIP,
                  enabled ? UI_COL_ACCENT : UI_COL_RULE, enabled ? UI_RADIUS_INPUT : 5);
  auto* text = label(obj, 0, 0, 0, UI_FONT_CAPTION,
                     enabled ? UI_COL_ON_ACCENT : UI_COL_CAPTION, title);
  lv_obj_center(text);
  if (enabled) {
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_color(obj, lv_color_hex(UI_COL_ON_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(obj, 2, LV_STATE_PRESSED);
  } else {
    lv_obj_add_state(obj, LV_STATE_DISABLED);
  }
  return obj;
}

// Only an explicit main-screen ID selection can use manual Assign.
// A retained NFC lookup after tag removal must never become an ID selection.
int selectedSpoolId() {
  return idSpoolActive() && !tag_present && sm_found && !sm_archived &&
         backendMode() == BACKEND_SPOOLMAN && sm_id > 0 ? sm_id : 0;
}

bool lcdAssignAllowed(int channel, int id) {
  return id ? wifi_ok && U1::assignByIdAllowed(channel, id) : U1::assignAllowed(channel);
}

void assignFromLcd(int channel) {
  const int id = selectedSpoolId();
  if (id) {
    if (lcdAssignAllowed(channel, id)) showSpoolIdPad(nullptr, channel, id);
    else Audio::play(Audio::Event::Error);
  } else if (!U1::requestAssign(channel)) {
    Audio::play(Audio::Event::Error);
  }
}

void build() {
  root = box(lv_scr_act(), 0, 0, 480, 320, UI_COL_GROUND, UI_COL_GROUND, 0);
  lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
#if FHS_SIGNATURE_ENABLED
  uiSignaturePlate(root,8,28,464,19,UI_COL_ACCENT_CHIP,UI_COL_RULE);
  status = label(root,15,30,450,UI_FONT_CAPTION,UI_COL_INK);
#elif defined(FILAMENT_HUB_U1)
  status = label(root, 9, headerHeight + 6, 462, UI_FONT_CAPTION, UI_COL_CAPTION);
#else
  auto* back = button(root, 8, 5, navWidth, 30, LV_SYMBOL_LEFT " " PRODUCT_BACK_LABEL, true);
  lv_obj_set_ext_click_area(back, 6);
  lv_obj_add_event_cb(back, [](lv_event_t*) { u1HideView(); }, LV_EVENT_CLICKED, nullptr);
  label(root, 133, 9, 230, UI_FONT_HEADLINE, UI_COL_INK, "Snapmaker U1");
  status = label(root, 9, 41, 462, UI_FONT_CAPTION, UI_COL_CAPTION);
#endif
  for (int e = 0; e < U1::channelCount; ++e) {
    auto& tile = tiles[e];
    tile.fullName[0] = '\0';
    tile.root = box(root, 8 + (e % 2) * 236, tileTop + (e / 2) * 111,
                    228, 105, UI_COL_CHIP, UI_COL_RULE, 7);
#if FHS_SIGNATURE_ENABLED
    lv_obj_set_style_radius(tile.root,UI_RADIUS_BOX,0);
    auto* head=uiSignaturePlate(tile.root,9,10,34,47,UI_COL_SURFACE,UI_COL_LINE);
    uiSignaturePlate(tile.root,20,5,12,7,UI_COL_CAPTION,UI_COL_CAPTION);
    auto* nozzle=uiSignaturePlate(tile.root,20,55,12,7,UI_COL_LINE,UI_COL_LINE);
    lv_obj_set_style_radius(nozzle,3,0);
    tile.swatch=uiSignaturePlate(head,5,12,21,21,UI_COL_SWATCH_NONE,UI_COL_LINE);
    lv_obj_set_style_radius(tile.swatch,LV_RADIUS_CIRCLE,0);
    tile.heading = label(tile.root,52,9,165,UI_FONT_SMALL,UI_COL_ACCENT);
#elif defined(FILAMENT_HUB_U1)
    tile.swatch = box(tile.root, 9, 5, 25, 25, UI_COL_SWATCH_NONE, UI_COL_RULE, 3);
    lv_obj_set_style_outline_color(tile.swatch, lv_color_hex(UI_COL_LINE), 0);
    lv_obj_set_style_outline_width(tile.swatch, 1, 0);
    tile.heading = label(tile.root, 41, 8, 175, &lv_font_montserrat_ext_14, UI_COL_INK);
#else
    tile.swatch = box(tile.root, 9, 10, 17, 17, UI_COL_SWATCH_NONE, UI_COL_RULE, 3);
    tile.heading = label(tile.root, 34, 8, 182, &lv_font_montserrat_ext_14, UI_COL_INK);
#endif
#if FHS_SIGNATURE_ENABLED
    tile.name = label(tile.root,52,29,165,UI_FONT_BODY,UI_COL_INK);
    tile.detail = label(tile.root,52,49,165,UI_FONT_CAPTION,UI_COL_CAPTION);
    tile.weight = label(tile.root,10,73,102,UI_FONT_TITLE,UI_COL_INK);
    tile.assign = button(tile.root,113,63,109,38,editionText("Assign"),false);
    lv_obj_set_ext_click_area(tile.assign,3);
#else
    tile.name = label(tile.root, 9, 33, 207, UI_FONT_BODY, UI_COL_INK);
    tile.detail = label(tile.root, 9, 52, 207, UI_FONT_CAPTION, UI_COL_CAPTION);
    tile.weight = label(tile.root, 9, 77, 100, &lv_font_montserrat_ext_14, UI_COL_INK);
    tile.assign = button(tile.root, 109, 68, 116, 36, editionText("Assign"), false);
    lv_obj_set_ext_click_area(tile.assign, 2);
#endif
    lv_obj_set_width(tile.heading, 119);
    lv_label_set_long_mode(tile.heading, LV_LABEL_LONG_SCROLL_CIRCULAR);
    auto* byId = button(tile.root, 175, 2, 47, 27, "ID", true);
    lv_obj_set_style_text_font(lv_obj_get_child(byId, 0), UI_FONT_SMALL, 0);
    lv_obj_add_event_cb(byId, [](lv_event_t* event) {
      auto* selected = static_cast<Tile*>(lv_event_get_user_data(event));
      showSpoolIdPad(nullptr, selected - tiles);
    }, LV_EVENT_CLICKED, &tile);
    tile.stock = false;
    lv_obj_set_style_bg_opa(tile.assign, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(tile.assign, lv_color_hex(UI_COL_GROUND), 0);
    lv_obj_set_style_border_color(tile.assign, lv_color_hex(UI_COL_ON_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(tile.assign, 2, LV_STATE_PRESSED);
    lv_obj_set_style_text_font(lv_obj_get_child(tile.assign, 0), UI_FONT_SMALL, 0);
    lv_obj_add_event_cb(tile.assign, [](lv_event_t* event) {
      auto* selected = static_cast<Tile*>(lv_event_get_user_data(event));
      assignFromLcd(selected - tiles);
    }, LV_EVENT_CLICKED, &tile);
  }
#ifdef FILAMENT_HUB_U1
  auto* footer = box(root, 8, 268, 464, 49, UI_COL_CHIP, UI_COL_RULE, 7);
  candidate = label(footer, 8, 3, 444, &lv_font_montserrat_ext_16, UI_COL_INK);
  assignment = label(footer, 8, 26, 444, &lv_font_montserrat_ext_14, UI_COL_INK);
#else
  assignment = label(root, 9, 279, 462, UI_FONT_CAPTION, UI_COL_INK);
  candidate = label(root, 9, 295, 462, UI_FONT_CAPTION, UI_COL_CAPTION);
#endif
}

void updateAssignButton(lv_obj_t* obj, bool enabled) {
  if (enabled == lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE)) return;
  if (enabled) {
    lv_obj_clear_state(obj, LV_STATE_DISABLED);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  } else {
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_state(obj, LV_STATE_DISABLED);
  }
  lv_obj_set_style_bg_color(obj, lv_color_hex(enabled ? UI_COL_ACCENT : UI_COL_GROUND), 0);
  lv_obj_set_style_border_color(obj, lv_color_hex(enabled ? UI_COL_ACCENT : UI_COL_RULE), 0);
  lv_obj_set_style_text_color(lv_obj_get_child(obj, 0),
                              lv_color_hex(enabled ? UI_COL_ON_ACCENT : UI_COL_CAPTION), 0);
}

void refresh() {
  const auto& snap = U1::snapshot();
  const uint32_t now = millis();
  const bool stale = snap.hasData && U1::stale(now);
  char text[160];
#ifdef FILAMENT_HUB_U1
  snprintf(text, sizeof(text), "U1 %s | %s | Spoolman %s%s",
           editionText(U1::linkText(snap.printer)), *snap.state ? editionText(snap.state) : "-",
           editionText(U1::linkText(snap.inventory)), stale ? editionText("  (stale)") : "");
#else
  snprintf(text, sizeof(text), "U1 %s  |  Spoolman %s  |  %s%s",
           editionText(U1::linkText(snap.printer)), editionText(U1::linkText(snap.inventory)),
           *snap.state ? editionText(snap.state) : "-", stale ? editionText("  (stale)") : "");
#endif
  if (U1::settings().stock)
    snprintf(text, sizeof(text), "%s | %s | %s", editionText("U1 via Stock Bridge"),
             editionText(U1::externalRfidStatus()), editionText(stale ? "U1 offline" : U1::linkText(snap.printer)));
  else
    snprintf(text, sizeof(text), "%s | %s | %s", editionText("U1 direct"),
             editionText(stale ? "Offline" : U1::linkText(snap.printer)), *snap.state ? editionText(snap.state) : "-");
  put(status, text);
  for (int e = 0; e < U1::channelCount; ++e) {
    const auto& ch = snap.channel[e];
    auto& tile = tiles[e];
    if (tile.stock != U1::settings().stock) {
      tile.stock = U1::settings().stock;
      const auto mode = tile.stock ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT;
      lv_label_set_long_mode(tile.name, mode);
      lv_label_set_long_mode(tile.detail, mode);
      lv_obj_set_style_bg_opa(tile.swatch, LV_OPA_COVER, 0);
    }
    const bool active = !stale && snap.active == e;
    char tools[12], id[12];
    U1::formatTools(ch.logicalMask, tools);
    if (ch.spoolId > 0) snprintf(id, sizeof(id), "#%d", ch.spoolId);
    else snprintf(id, sizeof(id), "-");
    snprintf(text, sizeof(text), "E%d  %s  %s%s", e, tools, id, active ? editionText("  Active") : "");
    put(tile.heading, text);
    const char* fullName = *ch.name ? ch.name : (ch.spoolId == 0 ? editionText("Unassigned") : "-");
    if (U1::settings().stock && *ch.color) {
      snprintf(text, sizeof(text), "#%s  %s", ch.color, fullName);
      fullName = text;
    }
    if (strcmp(tile.fullName, fullName)) {
      snprintf(tile.fullName, sizeof tile.fullName, "%s", fullName);
      lv_label_set_text(tile.name, tile.fullName);
    }
    const bool oldMeta = ch.metadata && (now - ch.metadataAt > 60000 ||
                                         snap.inventory != U1::Link::Online);
    snprintf(text, sizeof(text), "%s%s%s%s", ch.vendor, *ch.vendor && *ch.material ? " / " : "",
             ch.material, oldMeta ? editionText("  (stale)") : "");
    put(tile.detail, text);
    if (ch.hasWeight) snprintf(text, sizeof(text), "%.0f g", ch.grams);
    else snprintf(text, sizeof(text), "- g");
    put(tile.weight, text);
    const auto frame = lv_color_hex(active ? UI_COL_ACCENT : UI_COL_RULE);
    if (lv_obj_get_style_border_color(tile.root, 0).full != frame.full)
      lv_obj_set_style_border_color(tile.root, frame, 0);
    const auto color = lv_color_hex(*ch.color ? strtoul(ch.color, nullptr, 16) : UI_COL_SWATCH_NONE);
    if (lv_obj_get_style_bg_color(tile.swatch, 0).full != color.full)
      lv_obj_set_style_bg_color(tile.swatch, color, 0);
#ifdef FILAMENT_HUB_U1
    const auto edge = lv_color_hex(lv_color_brightness(color) >= 128 ? 0x000000 : 0xffffff);
    if (lv_obj_get_style_border_color(tile.swatch, 0).full != edge.full)
      lv_obj_set_style_border_color(tile.swatch, edge, 0);
#endif
  }
  char assignText[96];
  U1::assignStatus(assignText, true);
  const int selectedId = selectedSpoolId();
  auto spool = U1::candidate();
  if (selectedId) {
    spool.spoolId = selectedId;
    snprintf(spool.name, sizeof(spool.name), "%s", sm_filament_name);
  }
#ifdef FILAMENT_HUB_U1
  bool ready = false;
  bool alreadyAssigned = false;
  for (int e = 0; e < U1::channelCount; ++e) {
    ready |= lcdAssignAllowed(e, selectedId);
    alreadyAssigned |= spool.spoolId > 0 && snap.channel[e].spoolId == spool.spoolId;
  }

  const char* nfcText = "NFC: Waiting for a spool";
  const char* hint = "Scan a linked spool or tap ID";
  if (selectedId) {
    hint = "Assign unavailable for this spool";
  } else if (!nfc_ok) {
    nfcText = "NFC: Reader unavailable";
    hint = "Check the NFC reader";
  } else if (spool.spoolId) {
    hint = "Assign unavailable for this spool";
  } else if (sm_found && !lookupPending()) {
    nfcText = "NFC: Spool recognized";
    hint = U1::settings().stock ? "Scan this spool again to assign it" : "This tag cannot be used for Assign";
  } else if (tag_present && !lookupPending() && lookupUnknownIsCertain()) {
    nfcText = "NFC: Unknown tag";
    hint = "Link the spool in Filament Hub Station";
  } else if (tag_present) {
    nfcText = "NFC: Reading tag";
    hint = "Keep the tag by the reader";
  }

  // Keep the service's outcome visible even after the tag has been lifted.
  // In particular, an uncertain result must remain apparent to the operator.
  if (!*assignText || (ready && !U1::settings().stock)) {
    if (stale) hint = "U1 offline";
    else if (snap.printer == U1::Link::Offline || snap.inventory == U1::Link::Offline) {
      hint = snap.printer == U1::Link::Offline ? "U1 offline" : "Spoolman offline";
    } else if (ready) hint = "Ready to assign";
    else if (alreadyAssigned && snap.hasData && !stale) hint = "Spool already assigned";
    else if (spool.spoolId && !U1::settings().stock && !U1::settings().experimentalAssign) hint = "Assign disabled in Settings";
    snprintf(assignText, sizeof(assignText), "%s", editionText(hint));
  }
  lv_obj_set_style_text_color(assignment, lv_color_hex(ready ? UI_COL_GOOD : UI_COL_INK), 0);
  put(assignment, assignText);
  if (selectedId) snprintf(text, sizeof(text), "ID #%d  %s", selectedId, spool.name);
  else if (spool.spoolId) snprintf(text, sizeof(text), editionText("NFC: #%d  %s"), spool.spoolId, spool.name);
  else snprintf(text, sizeof(text), "%s", editionText(nfcText));
#else
  put(assignment, editionText(assignText));
  if (selectedId) snprintf(text, sizeof(text), "ID #%d  %s", selectedId, spool.name);
  else if (spool.spoolId) snprintf(text, sizeof(text), editionText("NFC candidate: #%d  %s"), spool.spoolId, spool.name);
  else snprintf(text, sizeof(text), editionText("NFC candidate: scan a spool linked through card_uids"));
#endif
  put(candidate, text);
}

void refreshAssignButtons() {
  const int id = selectedSpoolId();
  for (int e = 0; e < U1::channelCount; ++e)
    updateAssignButton(tiles[e].assign, lcdAssignAllowed(e, id));
}

void show() {
  if (!U1::settings().enabled) return;
  hideAllOverlays();
  if (!root) build();
  lv_obj_move_foreground(root);
  lv_obj_clear_flag(root, LV_OBJ_FLAG_HIDDEN);
#ifdef FILAMENT_HUB_U1
  lv_obj_move_foreground(lv_obj_get_parent(entry));
  paintTabs(true);
#endif
  refresh();
  refreshAssignButtons();
}

void setEntryVisible(bool visible) {
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  put(headerTitle,editionText("SPOOL"));
  lv_obj_set_width(headerTitle,70);
  lv_obj_set_pos(entry,82,1);
  if(visible) lv_obj_clear_flag(entry,LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(entry,LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_pos(colorEntry,visible?198:82,1);
#else
  put(headerTitle, visible ? PRODUCT_TITLE : PRODUCT_TITLE " " FW_VERSION);
  if (visible) {
    lv_obj_clear_flag(entry, LV_OBJ_FLAG_HIDDEN);
#ifdef FILAMENT_HUB_U1
    lv_obj_set_width(headerTitle, stationWidth);
    lv_obj_set_pos(entry, 8 + stationWidth + 4, 1);
#else
    lv_obj_align_to(entry, headerTitle, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
#endif
  } else {
    lv_obj_add_flag(entry, LV_OBJ_FLAG_HIDDEN);
#ifdef FILAMENT_HUB_U1
    lv_obj_set_width(headerTitle, 268);
#endif
  }
#endif
}

} // namespace

void u1BuildEntry(lv_obj_t* header, lv_obj_t* title) {
  headerTitle = title;
#ifdef FILAMENT_HUB_U1
  entry = button(header, 0, 0, navWidth, tabHeight, "SNAPMAKER U1", true);
#ifdef SPOOLMANSCALE_GUITION
  colorEntry=button(header,0,1,72,tabHeight,editionText("COLOR"),true);
  lv_obj_set_style_bg_color(colorEntry,lv_color_hex(UI_COL_CHIP),0);
  lv_obj_set_style_border_color(colorEntry,lv_color_hex(UI_COL_RULE),0);
  lv_obj_set_style_text_color(lv_obj_get_child(colorEntry,0),lv_color_hex(UI_COL_INK),0);
  lv_obj_set_style_text_font(lv_obj_get_child(colorEntry,0),&lv_font_montserrat_ext_12,0);
  lv_obj_add_flag(colorEntry,LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(colorEntry,[](lv_event_t*) {
    if (colorHeaderActive() || !Spectrum::reading().present) return;
    hideAllOverlays();
    openColorFromHeader(lv_obj_get_parent(colorEntry));
  },LV_EVENT_CLICKED,nullptr);
#endif
  lv_obj_set_style_text_font(lv_obj_get_child(entry, 0), &lv_font_montserrat_ext_12, 0);
  lv_obj_set_height(title, tabHeight);
  lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
  lv_obj_set_style_bg_color(title, lv_color_hex(UI_COL_ACCENT), 0);
  lv_obj_set_style_border_width(title, 1, 0);
  lv_obj_set_style_radius(title, UI_RADIUS_INPUT, 0);
  lv_obj_set_style_pad_top(title, 4, 0);
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_add_flag(title, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(title, [](lv_event_t*) {
#ifdef SPOOLMANSCALE_GUITION
    closeColorOverlay();
#endif
    u1HideView();
  }, LV_EVENT_CLICKED, nullptr);
  paintTabs(false);
#else
  entry = button(header, 0, 0, navWidth, 24, "Snapmaker U1 " LV_SYMBOL_RIGHT, true);
#endif
  // The header clips the touch area at y=26, keeping the status row below it free.
  lv_obj_set_ext_click_area(entry, 6);
  lv_obj_add_event_cb(entry, [](lv_event_t*) { show(); }, LV_EVENT_CLICKED, nullptr);
  setEntryVisible(U1::settings().enabled);
}

void u1HideView() {
  if (root) lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
#ifdef FILAMENT_HUB_U1
  if (entry) paintTabs(false);
#endif
}

void u1ViewTick() {
  if (!entry) return;
  const bool enabled = U1::settings().enabled;
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  if (lbl_hdr_ip) {
    const bool stock = U1::settings().stock;
    const auto& snap = U1::snapshot();
    const bool live = enabled && wifi_ok && !U1::stale(millis()) &&
        (!stock || (snap.stockBridgeOnline && snap.stockPrinterOnline));
    put(lbl_hdr_ip, stock ? "U1 BRIDGE" : "U1 DIRECT");
    const auto ink = lv_color_hex(live ? UI_COL_GOOD : UI_COL_BAD);
    if (lv_obj_get_style_text_color(lbl_hdr_ip, 0).full != ink.full)
      lv_obj_set_style_text_color(lbl_hdr_ip, ink, 0);
  }
#endif
  if (enabled == lv_obj_has_flag(entry, LV_OBJ_FLAG_HIDDEN)) {
    setEntryVisible(enabled);
  }
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  const bool active=colorHeaderActive();
  put(headerTitle,editionText("SPOOL"));
  put(lv_obj_get_child(colorEntry,0),editionText("COLOR"));
  const bool available = Spectrum::reading().present;
  if (available || active) lv_obj_clear_flag(colorEntry,LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(colorEntry,LV_OBJ_FLAG_HIDDEN);
  if (available) lv_obj_clear_state(colorEntry,LV_STATE_DISABLED);
  else lv_obj_add_state(colorEntry,LV_STATE_DISABLED);
  if(active!=colorTabActive) {
    colorTabActive=active;
    paintTabs(!active && root && !lv_obj_has_flag(root,LV_OBJ_FLAG_HIDDEN));
    if(active) {
      lv_obj_set_style_bg_color(headerTitle,lv_color_hex(UI_COL_CHIP),0);
      lv_obj_set_style_text_color(headerTitle,lv_color_hex(UI_COL_INK),0);
    }
    lv_obj_set_style_bg_color(colorEntry,lv_color_hex(active?UI_COL_ACCENT:UI_COL_CHIP),0);
    lv_obj_set_style_text_color(lv_obj_get_child(colorEntry,0),lv_color_hex(active?UI_COL_ON_ACCENT:UI_COL_INK),0);
  }
#endif
  if (!enabled) {
    if (root) {
      u1HideView();
      lv_obj_del(root);
      root = nullptr;
    }
    return;
  }
  if (!root || lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) return;
  const uint32_t now = millis();
  static uint32_t lastButtons = 0;
  if (now - lastButtons >= 60) {
    lastButtons = now;
    refreshAssignButtons();
  }
  static uint32_t last = 0;
  if (now - last >= 250) {
    last = now;
    refresh();
  }
}
