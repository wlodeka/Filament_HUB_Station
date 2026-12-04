#include "color_screen.h"
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include "app/app_state.h"
#include "hardware/as7341.h"
#include "services/optical_color.h"
#include "services/edition_spools.h"
#include "services/breadcrumb.h"
#include "edition_text.h"
#include "ui/theme.h"
#include "ui/ui_common.h"
#include "web/web_server.h"

namespace {
lv_obj_t *screen, *swatch, *values, *sensor, *calibration, *message, *measureBtn, *useBtn;
lv_obj_t *emptySwatch, *bandValues[8], *reviewPanel, *targetPanel, *colorNavHeader;
lv_obj_t *targetNfcButton, *targetNfcInfo;
lv_obj_t *manualBtn, *bars[8], *adjustPanel, *controls[3], *controlLabels[3],
         *adjustSwatch, *adjustLabel, *adjustEnable, *adjustHint, *adjustEnableLabel;
lv_timer_t* timer;
uint32_t token, job;
uint32_t inventoryJob, approval;
FilamentColorEdit::Context observedSpool;
FilamentColorEdit::Target target;
enum class InventoryAction { List, Review, Save };
InventoryAction inventoryAction;
uint32_t inventoryOffset, reviewedRevision;
int inventoryFilter;
char manualHex[7], reviewedHex[7], inventoryMessage[128];
void (*useColor)(const char*);
bool closing, editExisting, manualMode, headerMode, adjustDirty;
unsigned adjustmentPage;
uint32_t adjustmentRevision;
Optical::ColorProfile pendingProfile;
lv_obj_t *technical, *technicalInfo, *hexValue;
lv_obj_t* opticsPanel;
lv_obj_t *calPanel, *calStep, *calInstruction, *calStatus, *calCapture, *calBack;
lv_obj_t* opticsSliders[3];
lv_obj_t* opticsLabels[3];
constexpr uint32_t bandColors[] = {0x9E6AFF,0x656DFF,0x409FEA,0x28C88A,0x8CC943,0xF2BB3B,0xFE7352,0xE14457};
constexpr int spectralRailWidth=106;
constexpr const char* instructions[] = {
  "Empty the chamber and close it.", "Insert white reference filament and close the chamber.",
  "Insert black reference filament and close the chamber."
};

lv_obj_t* label(const char* text, int y, const lv_font_t* font = &lv_font_montserrat_ext_16) {
  auto* l = lv_label_create(screen);
  lv_obj_set_style_text_font(l,font,0);
  lv_obj_set_style_text_color(l,lv_color_hex(UI_COL_INK),0);
  lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
  lv_label_set_long_mode(l,LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l,448);
  lv_obj_align(l,LV_ALIGN_TOP_MID,0,y);
  lv_label_set_text(l,text);
  return l;
}
void caption(lv_obj_t* btn, const char* text) { lv_label_set_text(lv_obj_get_child(btn,0),editionText(text)); }
lv_obj_t* button(const char* text, int x, int w, lv_event_cb_t cb, int y=270, lv_obj_t* parent=nullptr) {
  auto* b = lv_btn_create(parent ? parent : screen);
  lv_obj_set_size(b,w,42);
  lv_obj_set_pos(b,x,y);
  lv_obj_set_ext_click_area(b,2);
  uiSignatureTile(b,UI_COL_ROW,UI_COL_RULE);
  lv_obj_set_style_bg_color(b,lv_color_hex(UI_COL_ROW),0);
  lv_obj_set_style_bg_color(b,lv_color_hex(UI_COL_SURFACE),LV_STATE_DISABLED);
  lv_obj_set_style_shadow_width(b,0,0);
  lv_obj_set_style_pad_hor(b,6,0);
  lv_obj_set_style_pad_ver(b,3,0);
  if (cb) lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,nullptr);
  auto* l = lv_label_create(b);
  lv_obj_set_style_text_color(l,lv_color_hex(UI_COL_INK),0);
  lv_obj_set_style_text_color(l,lv_color_hex(UI_COL_CAPTION),LV_STATE_DISABLED);
  lv_obj_set_style_text_font(l,&lv_font_montserrat_ext_14,0);
  lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
  lv_obj_set_width(l,w-14);
  lv_label_set_long_mode(l,LV_LABEL_LONG_WRAP);
  lv_obj_center(l);
  caption(b,text);
  return b;
}
void enabled(lv_obj_t* b, bool on) {
  if (!b) return;
  if (on) lv_obj_clear_state(b,LV_STATE_DISABLED);
  else lv_obj_add_state(b,LV_STATE_DISABLED);
  auto* label=lv_obj_get_child(b,0);
  if (on) lv_obj_clear_state(label,LV_STATE_DISABLED);
  else lv_obj_add_state(label,LV_STATE_DISABLED);
}
void cleanupDeferredDelete(lv_event_t* e);
void runDeferredDelete(void* target) {
  auto* obj = static_cast<lv_obj_t*>(target);
  lv_obj_remove_event_cb(obj, cleanupDeferredDelete);
  lv_obj_del(obj);
}
void cleanupDeferredDelete(lv_event_t* e) {
  // Closing a parent can release a child before its async callback runs.
  if (lv_event_get_target(e)==lv_event_get_current_target(e))
    lv_async_call_cancel(runDeferredDelete, lv_event_get_current_target(e));
}
bool deferDelete(lv_obj_t* obj) {
  if (!obj || lv_async_call(runDeferredDelete, obj) != LV_RES_OK) return false;
  lv_obj_add_event_cb(obj, cleanupDeferredDelete, LV_EVENT_DELETE, nullptr);
  lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  return true;
}
void closePanel(lv_obj_t*& panel) {
  if (deferDelete(panel)) panel = nullptr;
}
bool ownColor() {
  const auto& r = Color::result();
  return job && job == r.id && r.hex[0] && Spectrum::reading().present && Color::calibrated();
}
bool previewable() {
  return Color::result().originalHex[0] && Spectrum::reading().present && Color::calibrated();
}
const char* chosen() {
  return ownColor() ? (manualHex[0] ? manualHex : Color::result().hex) : "";
}
void showReview(JsonDocument& doc);
void showInventory(JsonDocument& doc);
void showTargets();
void cancelReview() {
  approval=0;
  closePanel(reviewPanel);
  if (!reviewPanel && colorNavHeader) lv_obj_move_foreground(colorNavHeader);
}
void closeTargets() {
  targetNfcButton=targetNfcInfo=nullptr;
  closePanel(targetPanel);
  if (!targetPanel && colorNavHeader && !reviewPanel) lv_obj_move_foreground(colorNavHeader);
}
void cancelAssignment() {
  inventoryJob=0;
  closeTargets();
  cancelReview();
}
const char* assignmentBlock() {
  if (!ownColor()) return "Measure color first.";
  if (Color::busy() || Spectrum::reading().busy || otaWebUploadActive() || inventoryJob)
    return "Optical operation unavailable";
  return editionColorBackendBlock();
}
bool canAssign() {
  return !assignmentBlock();
}
bool reviewCurrent() {
  return ownColor() && target.measurement == job && target.valid(editionColorContext()) &&
         Color::correctionRevision() == reviewedRevision && !strcmp(reviewedHex,chosen());
}
void assignMessage(const char* text) {
  snprintf(inventoryMessage,sizeof inventoryMessage,"%s",editionText(text));
}
void refreshTargetNfc() {
  if (!targetNfcButton) return;
  const auto current=editionColorContext();
  const bool recognized=current.matches(current);
  if (observedSpool.matches(current) && recognized) return;
  observedSpool=current;
  enabled(targetNfcButton,recognized);
  if (recognized) {
    lv_label_set_text_fmt(targetNfcInfo,"#%d   %s / %s / %s",current.spool,
                          sm_vendor_g,sm_material_global,sm_filament_name);
  } else {
    const char* text=editionText(current.uid[0] ? "Waiting for spool identification." : "No current NFC tag");
    if (strcmp(lv_label_get_text(targetNfcInfo),text)) lv_label_set_text(targetNfcInfo,text);
  }
}
void inventoryTick() {
  refreshTargetNfc();
  if (inventoryJob) {
    const char* response = editionSpoolResult(inventoryJob);
    if (response) {
      inventoryJob = 0;
      JsonDocument doc;
      const bool ok = !deserializeJson(doc,response) && (doc["ok"] | false);
      if (inventoryAction == InventoryAction::List) {
        if (targetPanel) showInventory(doc);
      } else if (!ok) {
        closeTargets();
        assignMessage(doc["message"] | "Could not verify the spool or filament. Review again.");
      } else if (inventoryAction == InventoryAction::Save) {
        assignMessage("Filament color updated");
      } else if (reviewCurrent() && (doc["spool"] | 0) == target.spool() &&
                 !strcmp(doc["next"] | "",reviewedHex)) {
        approval = doc["token"] | 0u;
        if (approval) { closeTargets(); showReview(doc); }
      } else {
        closeTargets();
        assignMessage("Could not verify the spool or filament. Review again.");
      }
    }
  }
  if (approval && !reviewCurrent()) {
    cancelReview();
    assignMessage("Could not verify the spool or filament. Review again.");
  }
}
lv_obj_t* panelBox(lv_obj_t* parent) {
  auto* box=lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box,480,320);
  lv_obj_clear_flag(box,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(box,lv_color_hex(UI_COL_GROUND),0);
  lv_obj_set_style_bg_opa(box,LV_OPA_COVER,0);
  uiSignaturePlate(box,3,7,474,306,UI_COL_SURFACE,UI_COL_RULE);
  return box;
}
lv_obj_t* panelText(lv_obj_t* parent,const char* text,int x,int y,const lv_font_t* font) {
  auto* l=lv_label_create(parent);
  lv_obj_set_style_text_font(l,font,0);
  lv_obj_set_style_text_color(l,lv_color_hex(UI_COL_INK),0);
  lv_label_set_text(l,text);lv_obj_set_pos(l,x,y);
  return l;
}
lv_obj_t* targetPage(const char* title, lv_event_cb_t back) {
  closeTargets();
  if (targetPanel) return nullptr;
  targetPanel=panelBox(screen);
  if (colorNavHeader) lv_obj_move_foreground(screen);
  buildSubHeader(targetPanel,editionText(title),back,nullptr,
                 [](lv_event_t*) {cancelAssignment();});
  return targetPanel;
}
void beginReview(int spool, const FilamentColorEdit::Context& nfc = {}) {
  if (!canAssign()) return;
  target = {nfc,spool,job};
  reviewedRevision=Color::correctionRevision();
  snprintf(reviewedHex,sizeof reviewedHex,"%s",chosen());
  inventoryAction=InventoryAction::Review;
  inventoryJob=editionInspectColor(target,reviewedHex);
  if (!inventoryJob) {
    closeTargets();
    assignMessage(editionColorBackendBlock() ? editionColorBackendBlock() :
                  "Could not verify the spool or filament. Review again.");
    return;
  }
  auto* page=targetPage("Assign color",[](lv_event_t*) {cancelAssignment();});
  if (page) panelText(page,editionText("Checking Spoolman…"),16,70,UI_FONT_TITLE);
}
void requestInventory(uint32_t offset, int spool) {
  if (!canAssign()) return;
  inventoryOffset=offset;
  inventoryFilter=spool;
  inventoryAction=InventoryAction::List;
  inventoryJob=editionListColorSpools(offset,spool,"");
  auto* page=targetPage("Choose spool from inventory",[](lv_event_t*) {cancelAssignment();showTargets();});
  if (page) panelText(page,editionText(inventoryJob ? "Checking Spoolman…" : "Spoolman unavailable."),
                      16,70,UI_FONT_BODY);
}
void showInventoryFilter() {
  auto* page=targetPage("Find by spool ID",[](lv_event_t*) {requestInventory(0,0);});
  if (!page) return;
  auto* id=panelText(page,"",20,53,UI_FONT_TITLE);
  auto* keys=lv_btnmatrix_create(page);
  static const char* map[]={"1","2","3","\n","4","5","6","\n","7","8","9","\n","0",LV_SYMBOL_BACKSPACE,LV_SYMBOL_OK,""};
  lv_btnmatrix_set_map(keys,map);
  lv_obj_set_size(keys,444,220);
  lv_obj_set_pos(keys,18,84);
  lv_obj_set_style_bg_color(keys,lv_color_hex(UI_COL_SURFACE),LV_PART_MAIN);
  lv_obj_set_style_bg_color(keys,lv_color_hex(UI_COL_ROW),LV_PART_ITEMS);
  lv_obj_set_style_text_color(keys,lv_color_hex(UI_COL_INK),LV_PART_ITEMS);
  lv_obj_set_style_text_font(keys,UI_FONT_TITLE,LV_PART_ITEMS);
  lv_obj_add_event_cb(keys,[](lv_event_t* e) {
    auto* label=static_cast<lv_obj_t*>(lv_event_get_user_data(e));
    auto* matrix=lv_event_get_target(e);
    const auto index=lv_btnmatrix_get_selected_btn(matrix);
    const char* key=lv_btnmatrix_get_btn_text(matrix,index);
    if (!key) return;
    char text[11]{};
    snprintf(text,sizeof text,"%s",lv_label_get_text(label));
    const size_t length=strlen(text);
    if (strcmp(key,LV_SYMBOL_OK)==0) {
      const auto value=strtoll(text,nullptr,10);
      if (value>0 && value<=INT32_MAX) requestInventory(0,int(value));
    } else if (strcmp(key,LV_SYMBOL_BACKSPACE)==0) {
      if (length) text[length-1]='\0';
      lv_label_set_text(label,text);
    } else if (length<sizeof text-1) {
      text[length]=key[0];
      lv_label_set_text(label,text);
    }
  },LV_EVENT_VALUE_CHANGED,id);
}
void showInventory(JsonDocument& doc) {
  auto* page=targetPage("Choose spool from inventory",[](lv_event_t*) {showTargets();});
  if (!page) return;
  const auto rows=doc["spools"].as<JsonArrayConst>();
  const bool ok=doc["ok"] | false;
  if (!ok || !rows.size()) panelText(page,editionText(ok ? "No matching spools." :
      (doc["message"] | "Spoolman unavailable.")),15,68,UI_FONT_BODY);
  int y=55;
  for (auto row : rows) {
    const int spool=row["id"] | 0;
    auto* entry=button("",12,456,nullptr,y,page);
    lv_obj_set_height(entry,45);
    lv_obj_add_event_cb(entry,[](lv_event_t* e) {
      beginReview(int(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
    },LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(spool)));
    const char* color=row["color"] | "";
    auto* chip=uiSignaturePlate(entry,4,6,24,24,
      FilamentColorEdit::validHex(color) ? strtoul(color,nullptr,16) : UI_COL_SURFACE,UI_COL_LINE);
    lv_obj_clear_flag(chip,LV_OBJ_FLAG_CLICKABLE);
    auto* name=panelText(entry,"",38,0,UI_FONT_SMALL);
    lv_obj_set_width(name,392);
    lv_obj_set_height(name,lv_font_get_line_height(UI_FONT_SMALL));
    lv_label_set_long_mode(name,LV_LABEL_LONG_DOT);
    lv_label_set_text_fmt(name,"#%d  %s",spool,row["name"] | "");
    auto* detail=panelText(entry,"",38,19,UI_FONT_CAPTION);
    lv_obj_set_width(detail,392);
    lv_obj_set_height(detail,lv_font_get_line_height(UI_FONT_CAPTION));
    lv_label_set_long_mode(detail,LV_LABEL_LONG_DOT);
    lv_label_set_text_fmt(detail,"%s / %s   %s%s",row["vendor"] | "-",row["material"] | "-",
                          *color ? "#" : "",color);
    y+=50;
  }
  auto* prev=button("Prev",12,94,[](lv_event_t*) {requestInventory(inventoryOffset-editionColorPageSize,0);},267,page);
  enabled(prev,inventoryOffset>=editionColorPageSize);
  auto* next=button("Next",114,94,[](lv_event_t*) {requestInventory(inventoryOffset+editionColorPageSize,0);},267,page);
  enabled(next,doc["more"] | false);
  button(inventoryFilter ? "Clear filter" : "Find by spool ID",228,240,[](lv_event_t*) {
    if (inventoryFilter) requestInventory(0,0);
    else showInventoryFilter();
  },267,page);
}
void showTargets() {
  auto* page=targetPage("Assign color",[](lv_event_t*) {cancelAssignment();});
  if (!page) return;
  observedSpool={};
  targetNfcButton=button("Recognized NFC spool",12,456,[](lv_event_t*) {beginReview(0,observedSpool);},62,page);
  targetNfcInfo=panelText(page,"",15,113,UI_FONT_SMALL);
  lv_obj_set_width(targetNfcInfo,449);
  lv_obj_set_height(targetNfcInfo,lv_font_get_line_height(UI_FONT_SMALL));
  lv_label_set_long_mode(targetNfcInfo,LV_LABEL_LONG_DOT);
  refreshTargetNfc();
  button("Choose spool from inventory",12,456,[](lv_event_t*) {requestInventory(0,0);},164,page);
  button("Cancel",12,150,[](lv_event_t*) {cancelAssignment();},267,page);
}
void showReview(JsonDocument& doc) {
  reviewPanel=panelBox(screen);
  if (colorNavHeader) lv_obj_move_foreground(screen);
  buildSubHeader(reviewPanel,editionText("Assign color"),[](lv_event_t*) {cancelReview();},
                 nullptr,[](lv_event_t*) {cancelReview();});
  auto* identity=panelText(reviewPanel,"",15,61,UI_FONT_TITLE);
  lv_obj_set_width(identity,449);
  lv_label_set_long_mode(identity,LV_LABEL_LONG_DOT);
  lv_label_set_text_fmt(identity,"#%d  |  %s",target.spool(),doc["name"] | "");
  auto* material=panelText(reviewPanel,"",15,92,UI_FONT_BODY);
  lv_obj_set_width(material,449);
  lv_label_set_long_mode(material,LV_LABEL_LONG_DOT);
  lv_label_set_text_fmt(material,"%s  /  %s",doc["vendor"] | "-",doc["material"] | "-");
  const char* colors[]={doc["old"] | "",reviewedHex};
  const char* labels[]={"Current color","New color"};
  for (int i=0;i<2;++i) {
    const int x=15+i*228;
    panelText(reviewPanel,editionText(labels[i]),x,125,UI_FONT_BODY);
    auto* sample=uiSignaturePlate(reviewPanel,x,148,63,38,
      FilamentColorEdit::validHex(colors[i]) ? strtoul(colors[i],nullptr,16) : UI_COL_SURFACE,UI_COL_LINE);
    lv_obj_clear_flag(sample,LV_OBJ_FLAG_CLICKABLE);
    auto* code=panelText(reviewPanel,"",x+72,155,UI_FONT_TITLE);
    lv_label_set_text_fmt(code,"%s%s",*colors[i] ? "#" : "-",colors[i]);
  }
  const int count=doc["count"] | 0;
  auto* uses=panelText(reviewPanel,"",15,198,UI_FONT_BODY);
  lv_label_set_text_fmt(uses,"%s: %d",editionText("Linked spools"),count);
  if (count>1) {
    auto* warning=panelText(reviewPanel,editionText(
      "This changes the color for all linked spools, including archived spools."),15,223,UI_FONT_BODY);
    lv_obj_set_width(warning,448);
    lv_label_set_long_mode(warning,LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(warning,lv_color_hex(UI_COL_WARN),0);
  }
  button("Save",10,150,[](lv_event_t*) {
    if (!approval || !canAssign() || !reviewCurrent()) {cancelReview();return;}
    inventoryJob=editionUpdateColor(target,approval,reviewedHex);
    if (inventoryJob) {
      inventoryAction=InventoryAction::Save;
      cancelReview();
    } else {
      snprintf(inventoryMessage,sizeof inventoryMessage,"%s",editionText("Optical operation unavailable"));
      cancelReview();
    }
  },273,reviewPanel);
  button("Cancel",320,150,[](lv_event_t*) {cancelReview();},273,reviewPanel);
}
void updateAdjust(lv_event_t* e) {
  const int a=lv_slider_get_value(controls[0]), b=lv_slider_get_value(controls[1]), c=lv_slider_get_value(controls[2]);
  uint8_t rgb[]={uint8_t(a),uint8_t(b),uint8_t(c)};
  constexpr const char* names[][3]={{"Saturation (%)","Red hue correction (°)","Brightness (%)"},
    {"Extra saturation (%)","Detail red hue (°)","Orange hue (°)"},
    {"Yellow brightness (%)","Blue brightness (%)","Green brightness (%)"}};
  int numbers[]={a,b,c};
  if(!manualMode) {
    if (e) adjustDirty = true;
    if(adjustmentPage==0 && e) {
      pendingProfile.base={100+5*a,b-30,lv_obj_has_state(adjustEnable,LV_STATE_CHECKED),80+5*c};
    } else if(adjustmentPage==1 && e) {
      pendingProfile.detail.enabled=lv_obj_has_state(adjustEnable,LV_STATE_CHECKED);
      pendingProfile.detail.saturation=100+5*a;
      pendingProfile.detail.red=b-15;
      pendingProfile.detail.orange=c-15;
    } else if (adjustmentPage==2 && e) {
      pendingProfile.detail.yellow=80+a; pendingProfile.detail.blue=80+b; pendingProfile.detail.green=80+c;
    }
    const auto& base = pendingProfile.base;
    const auto& detail = pendingProfile.detail;
    const int values[][3] = {{base.saturation,base.hue,base.brightness},
      {detail.saturation,detail.red,detail.orange},{detail.yellow,detail.blue,detail.green}};
    std::copy_n(values[adjustmentPage],3,numbers);
    lv_label_set_text(adjustHint,editionText(adjustDirty ? "Unsaved correction preview" : "Saved correction"));
    if (adjustmentPage<2)
      lv_label_set_text(adjustEnableLabel,editionText(lv_obj_has_state(adjustEnable,LV_STATE_CHECKED) ? "On" : "Off"));
  }
  for(int i=0;i<3;++i) {
    if (manualMode) {
      lv_label_set_text_fmt(controlLabels[i],"%c  %d","RGB"[i],numbers[i]);
      continue;
    }
    const char* heading=editionText(names[adjustmentPage][i]);
    const char* suffix=strrchr(heading,'(');
    if (!suffix || suffix==heading) lv_label_set_text_fmt(controlLabels[i],"%s  %d",heading,numbers[i]);
    else {
      char name[96];
      snprintf(name,sizeof name,"%.*s",int(suffix-heading-1),heading);
      lv_label_set_text_fmt(controlLabels[i],"%s  %d%s",name,numbers[i],suffix[1]=='%'?"%":"°");
    }
  }
  if(manualMode || previewable()) {
    if(!manualMode) Optical::correctProfile(Color::result().originalRgb,pendingProfile,rgb);
    char hex[7];
    Optical::hex(rgb,hex);
    lv_obj_set_style_bg_color(adjustSwatch,lv_color_hex(strtoul(hex,nullptr,16)),0);
    lv_label_set_text_fmt(adjustLabel,"#%s",hex);
  } else lv_label_set_text(adjustLabel,"-");
}
void drawAdjust() {
  adjustPanel=panelBox(screen);
  panelText(adjustPanel,editionText(manualMode?"Edit Color":adjustmentPage==0?"Color Correction":
    "Advanced color correction"),12,manualMode?29:18,
    !manualMode && adjustmentPage ? &lv_font_montserrat_ext_14 : &lv_font_montserrat_ext_18);
  if(!manualMode) {
    adjustHint=panelText(adjustPanel,"",12,47,&lv_font_montserrat_ext_12);
    if (adjustmentPage) {
      auto* page=panelText(adjustPanel,"",220,233,&lv_font_montserrat_ext_14);
      lv_label_set_text_fmt(page,"%u/2",adjustmentPage);
    }
  }
  adjustLabel=panelText(adjustPanel,"-",manualMode?215:345,manualMode?41:64,
                        manualMode?&lv_font_montserrat_ext_18:&lv_font_montserrat_ext_20);
  if (!manualMode) {
    lv_obj_set_width(adjustLabel,124);
    lv_obj_set_style_text_align(adjustLabel,LV_TEXT_ALIGN_CENTER,0);
  }
  adjustSwatch=lv_obj_create(adjustPanel);
  lv_obj_set_size(adjustSwatch,manualMode?147:124,manualMode?58:46);
  lv_obj_set_pos(adjustSwatch,manualMode?321:345,manualMode?28:13);
  lv_obj_clear_flag(adjustSwatch,LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(adjustSwatch,lv_color_hex(UI_COL_GROUND),0);
  if(!manualMode && adjustmentPage<2) {
    adjustEnable=lv_switch_create(adjustPanel);
    lv_obj_set_size(adjustEnable,48,25);
    lv_obj_set_pos(adjustEnable,286,15);
    adjustEnableLabel=panelText(adjustPanel,"",267,45,&lv_font_montserrat_ext_12);
    lv_obj_set_width(adjustEnableLabel,78);
    lv_obj_set_style_text_align(adjustEnableLabel,LV_TEXT_ALIGN_CENTER,0);
    if(adjustmentPage==0 ? pendingProfile.base.enabled : pendingProfile.detail.enabled)
      lv_obj_add_state(adjustEnable,LV_STATE_CHECKED);
  }
  int vals[3];
  if(manualMode) {
    const uint32_t color=strtoul(chosen(),nullptr,16);
    for(int i=0;i<3;++i) vals[i]=(color>>(16-i*8))&255;
  } else if(adjustmentPage==0) {
    const auto c=pendingProfile.base;
    vals[0]=(c.saturation-100)/5; vals[1]=c.hue+30; vals[2]=(c.brightness-80)/5;
  } else if(adjustmentPage==1) {
    const auto d=pendingProfile.detail;
    vals[0]=(d.saturation-100)/5; vals[1]=d.red+15; vals[2]=d.orange+15;
  } else {
    vals[0]=pendingProfile.detail.yellow-80; vals[1]=pendingProfile.detail.blue-80; vals[2]=pendingProfile.detail.green-80;
  }
  constexpr int ranges[][3]={{24,30,10},{16,35,45},{40,50,50}};
  constexpr uint32_t tints[]={0xE94A53,0x33C882,0x479DF4};
  for(int i=0;i<3;++i) {
    const int y=(manualMode?101:85)+i*(manualMode?53:45);
    controlLabels[i]=panelText(adjustPanel,"",17,y,&lv_font_montserrat_ext_14);
    controls[i]=lv_slider_create(adjustPanel);
    lv_obj_set_size(controls[i],440,17);
    lv_obj_set_pos(controls[i],20,y+19);
    lv_obj_set_ext_click_area(controls[i],9);
    lv_obj_set_style_bg_color(controls[i],lv_color_hex(manualMode?tints[i]:UI_COL_ACCENT),LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(controls[i],lv_color_hex(manualMode?tints[i]:UI_COL_ACCENT),LV_PART_KNOB);
    lv_slider_set_range(controls[i],0,manualMode?255:ranges[adjustmentPage][i]);
    lv_slider_set_value(controls[i],vals[i],LV_ANIM_OFF);
  }
  updateAdjust(nullptr);
  for(auto* slider:controls) lv_obj_add_event_cb(slider,updateAdjust,LV_EVENT_VALUE_CHANGED,nullptr);
  if(!manualMode && adjustmentPage<2) lv_obj_add_event_cb(adjustEnable,updateAdjust,LV_EVENT_VALUE_CHANGED,nullptr);
  if(!manualMode) {
    if (adjustmentPage) {
      button("Base correction",8,175,[](lv_event_t*) {
        closePanel(adjustPanel); if (adjustPanel) return;
        adjustmentPage=0; drawAdjust();
      },222,adjustPanel);
      button(adjustmentPage==1?"Next page":"Previous page",324,148,[](lv_event_t*) {
        crumbSet("color: advanced correction page");
        closePanel(adjustPanel); if (adjustPanel) return;
        adjustmentPage=3-adjustmentPage; drawAdjust();
      },222,adjustPanel);
    } else {
      button("Advanced color correction",242,230,[](lv_event_t*) {
        closePanel(adjustPanel); if (adjustPanel) return;
        adjustmentPage=1; drawAdjust();
      },222,adjustPanel);
    }
    button("Defaults",166,146,[](lv_event_t*) {
      closePanel(adjustPanel); if (adjustPanel) return;
      pendingProfile={}; adjustDirty=true; drawAdjust();
    },272,adjustPanel);
  }
  button(manualMode?"Use color":"Save",8,146,[](lv_event_t*) {
    if(manualMode) {
      if(!ownColor()) {closePanel(adjustPanel);return;}
      const uint8_t rgb[]={uint8_t(lv_slider_get_value(controls[0])),uint8_t(lv_slider_get_value(controls[1])),
                           uint8_t(lv_slider_get_value(controls[2]))};
      Optical::hex(rgb,manualHex);
      Color::noteManualColor(job,manualHex,Color::ManualSource::Lcd);
    } else if(adjustDirty && !Color::setColorProfile(pendingProfile,adjustmentRevision)) {
      lv_label_set_text(adjustHint,editionText(
        adjustmentRevision == Color::correctionRevision() ? "Optical operation unavailable" : "Settings changed. Reopen editor."));
      return;
    }
    closePanel(adjustPanel);
  },272,adjustPanel);
  button("Cancel",324,148,[](lv_event_t*) {closePanel(adjustPanel);},272,adjustPanel);
}
void openAdjust(bool manual) {
  if(adjustPanel || (manual && !ownColor())) return;
  crumbSet(manual ? "color: open manual editor" : "color: open correction");
  manualMode=manual; adjustmentPage=0; adjustDirty=false;
  pendingProfile=Color::colorProfile(); adjustmentRevision=Color::correctionRevision(); drawAdjust();
}
void close();
void refreshCalibration() {
  const int stage = Color::calibrationStage(token);
  const auto& r = Color::result();
  const bool completed = stage == 3;
  const bool active = stage >= 0 && stage < 3;
  const bool busy = Color::busy() || Spectrum::reading().busy || otaWebUploadActive();
  if (stage >= 0) lv_label_set_text_fmt(calStep,"%d/3",std::min(stage+1,3));
  else lv_label_set_text(calStep,"-");
  lv_label_set_text(calInstruction,active ? editionText(instructions[stage]) : "");
  const char* status = "";
  if (completed) status = "Optical calibration saved";
  else if (!active) status = "Optical operation unavailable";
  else if (job && r.id == job) status = r.status;
  else if (!Spectrum::reading().present) status = "Sensor unavailable";
  lv_label_set_text(calStatus,editionText(status));
  enabled(calCapture,active && !busy && Spectrum::reading().present);
  caption(calBack,active ? "Cancel" : "Back");
}
void openCalibration() {
  if (calPanel || !(token=Color::beginCalibration())) return;
  crumbSet("color: open calibration");
  calPanel=panelBox(screen);
  panelText(calPanel,editionText("Optical Calibration"),16,34,&lv_font_montserrat_ext_20);
  calStep=panelText(calPanel,"",416,37,&lv_font_montserrat_ext_18);
  calInstruction=panelText(calPanel,"",16,98,&lv_font_montserrat_ext_18);
  lv_obj_set_width(calInstruction,448);
  lv_obj_set_style_text_align(calInstruction,LV_TEXT_ALIGN_CENTER,0);
  calStatus=panelText(calPanel,"",16,188,&lv_font_montserrat_ext_14);
  lv_obj_set_width(calStatus,448);
  lv_obj_set_style_text_align(calStatus,LV_TEXT_ALIGN_CENTER,0);
  calCapture=button("Capture reference",12,210,[](lv_event_t*) {
    if (otaWebUploadActive()) return;
    crumbSet("color: capture reference");
    const uint32_t id=Color::capture(token);
    if (id) job=id;
    refreshCalibration();
  },263,calPanel);
  calBack=button("Cancel",324,148,[](lv_event_t*) {
    crumbSet("color: leave calibration");
    closePanel(calPanel); if (calPanel) return;
    if (Color::calibrationStage(token)==3) Color::discard(token);
    else Color::cancelCalibration(token);
    token=job=0;
  },263,calPanel);
  refreshCalibration();
}
void updateOptics(lv_event_t*) {
  const int gain=lv_slider_get_value(opticsSliders[0]);
  const int time=lv_slider_get_value(opticsSliders[1]);
  const int current=4+2*lv_slider_get_value(opticsSliders[2]);
  char strength[12];
  if(gain) snprintf(strength,sizeof strength,"%dx",1<<(gain-1));
  else snprintf(strength,sizeof strength,"0.5x");
  lv_label_set_text_fmt(opticsLabels[0],"%s: %s",editionText("Gain"),strength);
  lv_label_set_text_fmt(opticsLabels[1],"%s: %d ms",editionText("Integration"),time);
  lv_label_set_text_fmt(opticsLabels[2],"%s: %d mA",editionText("LED current (mA)"),current);
}
void openOptics() {
  if(opticsPanel) return;
  crumbSet("color: open optical parameters");
  opticsPanel=panelBox(screen);
  panelText(opticsPanel,editionText("Optical parameters"),14,30,&lv_font_montserrat_ext_20);
  auto* notice=panelText(opticsPanel,editionText("Changing measurement settings requires a new optical calibration."),
                          14,60,&lv_font_montserrat_ext_12);
  lv_obj_set_width(notice,452);
  const auto p=Color::profile();
  const int lo[]={0,5,0},hi[]={10,100,3}, v[]={p.gain,p.ms,(p.current-4)/2};
  for(int i=0;i<3;++i) {
    opticsLabels[i]=panelText(opticsPanel,"",15,92+i*51,&lv_font_montserrat_ext_14);
    auto* slider=opticsSliders[i]=lv_slider_create(opticsPanel);
    lv_obj_set_size(slider,440,17);lv_obj_set_pos(slider,20,113+i*51);
    lv_obj_set_ext_click_area(slider,9);
    lv_obj_set_style_bg_color(slider,lv_color_hex(UI_COL_ACCENT),LV_PART_INDICATOR);
    lv_slider_set_range(slider,lo[i],hi[i]);lv_slider_set_value(slider,v[i],LV_ANIM_OFF);
    lv_obj_add_event_cb(slider,updateOptics,LV_EVENT_VALUE_CHANGED,nullptr);
  }
  updateOptics(nullptr);
  button("Save",8,146,[](lv_event_t*) {
    const Optical::Profile requested{uint8_t(lv_slider_get_value(opticsSliders[0])),
      uint8_t(lv_slider_get_value(opticsSliders[1])),uint8_t(4+2*lv_slider_get_value(opticsSliders[2]))};
    if(requested==Color::profile() || Color::configure(requested)) closePanel(opticsPanel);
  },272,opticsPanel);
  button("Cancel",324,148,[](lv_event_t*) {closePanel(opticsPanel);},272,opticsPanel);
}
void refreshTechnical() {
  const auto p=Color::profile();
  char gain[8]="0.5";
  if (p.gain) snprintf(gain,sizeof gain,"%u",1u<<(p.gain-1));
  char text[230];
  snprintf(text,sizeof text,"%s: %s\n%s\n%s: %s×  |  %u ms  |  %u mA",
    "AS7341",editionText(Spectrum::reading().present?"Sensor ready":"Sensor unavailable"),
    editionText(Color::calibrated() ? "Optical calibration valid" : "Optical calibration required"),
    editionText("Optical parameters"),gain,unsigned(p.ms),unsigned(p.current));
  if (strcmp(lv_label_get_text(technicalInfo),text)) lv_label_set_text(technicalInfo,text);
}
void openTechnical() {
  if(technical) return;
  technical=panelBox(screen);
  buildSubHeader(technical,editionText("Analyzer settings"),[](lv_event_t*) {close();},
                 nullptr,[](lv_event_t*) {close();});
  button("Optical Calibration",10,225,[](lv_event_t*) {openCalibration();},70,technical);
  button("Color Correction",245,225,[](lv_event_t*) {openAdjust(false);},70,technical);
  button("Optical parameters",10,225,[](lv_event_t*) {openOptics();},119,technical);
  technicalInfo=panelText(technical,"",14,168,&lv_font_montserrat_ext_12);
  lv_obj_set_width(technicalInfo,452);
  refreshTechnical();
  button("Diagnostics",245,225,[](lv_event_t*) {
    if(opticsPanel) return;
    crumbSet("color: open diagnostics");
    opticsPanel=panelBox(screen);
    panelText(opticsPanel,editionText("Raw AS7341 diagnostics"),14,30,&lv_font_montserrat_ext_20);
    const auto& sensor=Spectrum::reading();
    panelText(opticsPanel,editionText(sensor.present?"Sensor ready":"Sensor unavailable"),14,62,&lv_font_montserrat_ext_14);
    const auto& result=Color::result();
    for(int i=0;i<10;++i) {
      char value[37], field[8];
      if(i<8) snprintf(field,sizeof field,"F%d",i+1);
      else snprintf(field,sizeof field,"%s",i==8?"CLEAR":"NIR");
      if(result.rawValid) snprintf(value,sizeof value,"%s   %u",field,unsigned(result.raw[i]));
      else snprintf(value,sizeof value,"%s   -",field);
      panelText(opticsPanel,value,14+240*(i/5),91+28*(i%5),&lv_font_montserrat_ext_16);
    }
    button("Back",324,148,[](lv_event_t*) {closePanel(opticsPanel);},272,opticsPanel);
  },119,technical);
  auto* reset=button("Reset optical settings",10,225,[](lv_event_t*) {
    auto* box=lv_msgbox_create(technical,editionText("Reset optical settings"),
      editionText("Reset optical settings and references?"),nullptr,true);
    lv_obj_set_size(box,390,166); lv_obj_center(box);
    button("Confirm",12,146,[](lv_event_t* e) {
      if(Color::configure({},true)) deferDelete(lv_obj_get_parent(lv_event_get_target(e)));
    },109,box);
  },226,technical);
  lv_obj_set_style_bg_color(reset,lv_color_hex(UI_COL_BAD_BG),0);
  lv_obj_set_style_text_color(lv_obj_get_child(reset,0),lv_color_hex(UI_COL_BAD_TEXT),0);
}
void refresh(lv_timer_t*) {
  if (!screen || closing) return;
  if (calPanel) {refreshCalibration(); return;}
  if (technical) refreshTechnical();
  const auto& r = Color::result();
  const bool present = Spectrum::reading().present;
  const bool busy = Color::busy() || Spectrum::reading().busy || otaWebUploadActive();
  if (!useColor) inventoryTick();
  lv_label_set_text(sensor,editionText(present ? "Sensor ready" : "Sensor unavailable"));
  lv_label_set_text(calibration,editionText(Color::calibrated() ? "Optical calibration valid" : "Optical calibration required"));
  lv_label_set_text(message,editionText(job && job == r.id ? r.status : ""));
  if (inventoryMessage[0]) lv_label_set_text(message,inventoryMessage);
  if (inventoryJob) lv_label_set_text(message,editionText("Checking Spoolman…"));
  if (!useColor && !inventoryJob && !inventoryMessage[0] && assignmentBlock())
    lv_label_set_text(message,editionText(assignmentBlock()));
  else if (editExisting && !inventoryJob && !inventoryMessage[0])
    lv_label_set_text_fmt(message,"%s  #%d",editionText("Recognized spool"),observedSpool.spool);
  enabled(measureBtn,present && !busy && !inventoryJob);
  enabled(manualBtn,ownColor() && !busy && !inventoryJob);
  enabled(useBtn,useColor ? ownColor() && !busy : canAssign());
  const uint32_t rgb = strtoul(chosen(),nullptr,16);
  const bool hasColor=ownColor();
  lv_obj_set_style_bg_color(swatch,lv_color_hex(hasColor ? rgb : UI_COL_SURFACE),0);
  if (hasColor) lv_obj_add_flag(emptySwatch,LV_OBJ_FLAG_HIDDEN);
  else lv_obj_clear_flag(emptySwatch,LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text_fmt(hexValue,"%s%s",hasColor?"#":"",hasColor?chosen():"-");
  if (hasColor) lv_label_set_text_fmt(values,"RGB %u/%u/%u%s",
    unsigned(rgb>>16),unsigned((rgb>>8)&255),unsigned(rgb&255),manualHex[0]?" *":"");
  else lv_label_set_text(values,"-");
  unsigned full=0;
  const bool hasSpectrum=present && r.id==job && job && r.rawValid;
  if(hasSpectrum) for(int i=0;i<8;++i) full=std::max(full,unsigned(r.raw[i]));
  for(int i=0;i<8;++i) {
    char count[6]="-";
    if (hasSpectrum) snprintf(count,sizeof count,"%u",unsigned(r.raw[i]));
    if (strcmp(lv_label_get_text(bandValues[i]),count)) lv_label_set_text(bandValues[i],count);
    const unsigned fill=full ? unsigned(r.raw[i])*spectralRailWidth/full : 0;
    if (!fill) lv_obj_add_flag(bars[i],LV_OBJ_FLAG_HIDDEN);
    else {
      lv_obj_set_width(bars[i],fill);
      lv_obj_clear_flag(bars[i],LV_OBJ_FLAG_HIDDEN);
    }
  }
}
void close() {
  if (!screen || closing) return;
  crumbSet("color: close analyzer");
  closing = deferDelete(screen);
}
}

void openColorScreen(lv_obj_t* parent, void (*use)(const char*), bool existing) {
  if (screen || !Spectrum::reading().present) return;
  token = job = 0;
  inventoryJob=approval=0;
  adjustPanel=technical=opticsPanel=calPanel=reviewPanel=targetPanel=nullptr;
  targetNfcButton=targetNfcInfo=nullptr;
  headerMode=false;
  colorNavHeader=nullptr;
  manualHex[0]=inventoryMessage[0]=0;
  observedSpool=editionColorContext();
  editExisting=existing;
  useColor = use;
  closing = false;
  crumbSet("color: open analyzer");
  screen = lv_obj_create(parent);
  lv_obj_set_pos(screen,0,0);
  lv_obj_set_size(screen,480,320);
  lv_obj_set_style_bg_color(screen,lv_color_hex(UI_COL_GROUND),0);
  lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);
  lv_obj_set_style_pad_all(screen,0,0);
  lv_obj_set_style_border_width(screen,0,0);
  lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
  label(editionText("Color Analyzer"),27,&lv_font_montserrat_ext_20);
  const bool instrument=!use;
  const int readoutHeight=instrument?158:128;
  const int statusY=instrument?216:182;
  const int actionY=instrument?267:226;
  const int channelStep=instrument?16:13;
  uiSignaturePlate(screen,6,52,234,readoutHeight,UI_COL_ROW,UI_COL_RULE);
  uiSignaturePlate(screen,244,52,230,readoutHeight,UI_COL_ROW,UI_COL_RULE);
  uiSignaturePlate(screen,6,statusY,468,instrument?44:40,UI_COL_SURFACE,UI_COL_RULE);
  swatch=uiSignaturePlate(screen,12,56,222,instrument?90:76,UI_COL_SURFACE,UI_COL_LINE);
  emptySwatch=panelText(swatch,editionText("No measurement yet"),0,0,UI_FONT_BODY);
  lv_obj_set_style_text_color(emptySwatch,lv_color_hex(UI_COL_CAPTION),0);
  lv_obj_center(emptySwatch);
  hexValue=panelText(screen,"",12,instrument?148:132,&lv_font_montserrat_ext_28);
  values=panelText(screen,"",12,instrument?184:166,&lv_font_montserrat_ext_14);
  sensor=panelText(screen,"",12,statusY+3,&lv_font_montserrat_ext_12);
  calibration=panelText(screen,"",241,statusY+3,&lv_font_montserrat_ext_12);
  panelText(screen,editionText("Relative channel levels"),251,55,&lv_font_montserrat_ext_12);
  message = label("",statusY+18,&lv_font_montserrat_ext_12);
  for(int i=0;i<8;++i) {
    auto* track=lv_obj_create(screen);
    lv_obj_remove_style_all(track); lv_obj_clear_flag(track,LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(track,222,12); lv_obj_set_pos(track,246,71+i*channelStep);
    auto* l=lv_label_create(track);
    lv_obj_set_style_text_color(l,lv_color_hex(UI_COL_INK),0);
    lv_obj_set_style_text_font(l,&lv_font_montserrat_ext_10,0);
    lv_label_set_text_fmt(l,"F%d  %d",i+1, i==0?415:i==1?445:i==2?480:i==3?515:i==4?555:i==5?590:i==6?630:680);
    bars[i]=lv_obj_create(track);
    lv_obj_remove_style_all(bars[i]); lv_obj_clear_flag(bars[i],LV_OBJ_FLAG_CLICKABLE);
    auto* rail=lv_obj_create(track);
    lv_obj_remove_style_all(rail);lv_obj_clear_flag(rail,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(rail,75,2);lv_obj_set_size(rail,spectralRailWidth,8);
    lv_obj_set_style_radius(rail,4,0);
    lv_obj_set_style_bg_color(rail,lv_color_hex(UI_COL_LINE_SOFT),0);lv_obj_set_style_bg_opa(rail,LV_OPA_COVER,0);
    lv_obj_move_background(rail);
    lv_obj_set_pos(bars[i],75,2); lv_obj_set_size(bars[i],0,8);
    lv_obj_add_flag(bars[i],LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(bars[i],lv_color_hex(bandColors[i]),0);
    lv_obj_set_style_bg_opa(bars[i],LV_OPA_COVER,0);
    lv_obj_set_style_radius(bars[i],4,0);
    bandValues[i]=panelText(track,"-",183,0,&lv_font_montserrat_ext_10);
    lv_obj_set_width(bandValues[i],37);
    lv_obj_set_style_text_align(bandValues[i],LV_TEXT_ALIGN_RIGHT,0);
  }
  measureBtn = button(instrument?"Measure":"Measure color",8,instrument?108:146,[](lv_event_t*) {
    if (otaWebUploadActive()) return;
    const auto id = Color::measure();
    if (id) {job=id; manualHex[0]=inventoryMessage[0]=0; approval=0;}
    else lv_label_set_text(message,editionText("Optical operation unavailable"));
  },actionY);
  lv_obj_set_style_bg_color(measureBtn,lv_color_hex(UI_COL_ACCENT),0);
  lv_obj_set_style_text_color(lv_obj_get_child(measureBtn,0),lv_color_hex(UI_COL_ON_ACCENT),0);
  lv_obj_set_style_text_color(lv_obj_get_child(measureBtn,0),lv_color_hex(UI_COL_CAPTION),LV_STATE_DISABLED);
  manualBtn=button(instrument?"Edit":"Edit Color",instrument?124:166,instrument?92:146,[](lv_event_t*) {openAdjust(true);},actionY);
  useBtn = button(instrument?"Assign color":"Use color",instrument?224:166,146,[](lv_event_t*) {
    if (!ownColor() || Color::busy()) return;
    if (!useColor) {
      if (!canAssign()) return;
      inventoryMessage[0]=0;
      showTargets();
      return;
    }
    char hex[7];
    memcpy(hex,chosen(),sizeof hex);
    const auto apply=useColor;
    close();
    apply(hex);
  },instrument?actionY:270);
  button(use?"Cancel":"Back",instrument?378:324,instrument?94:148,[](lv_event_t*) {close();},instrument?actionY:270);
  timer = lv_timer_create(refresh,150,nullptr);
  lv_obj_add_event_cb(screen,[](lv_event_t* e) {
    if (lv_event_get_target(e)!=screen) return;
    crumbSet("color: release analyzer");
    if (timer) lv_timer_del(timer);
    timer = nullptr;
    Color::cancelMeasurement(job);
    Color::cancelCalibration(token);
    Color::discard(token);
    adjustPanel=technical=opticsPanel=calPanel=reviewPanel=targetPanel=nullptr;
    targetNfcButton=targetNfcInfo=nullptr;
    token=job=0;
    screen = nullptr;
    headerMode = false;
    colorNavHeader=nullptr;
  },LV_EVENT_DELETE,nullptr);
  refresh(nullptr);
}
void openColorFromHeader(lv_obj_t* header) {
  if(screen || !Spectrum::reading().present) return;
  openColorScreen(lv_obj_get_parent(header));
  headerMode=screen!=nullptr;
  if(headerMode) {
    colorNavHeader=header;
    lv_obj_move_foreground(header);
  }
}
void openColorSetup(lv_obj_t* parent) {
  if(screen || !Spectrum::reading().present) return;
  openColorScreen(parent);
  if(screen) openTechnical();
}
bool colorHeaderActive(){return headerMode && screen && !closing;}
void closeColorOverlay(){close();}
#endif
