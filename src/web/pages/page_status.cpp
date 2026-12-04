// The landing page. It used to be the firmware upload, which meant browsing
// the device address dropped the visitor straight into a file picker with no
// way to reach anything else.
#include "web/web_pages.h"
#include "hardware/as7341.h"
#include "services/optical_color.h"
#include "hardware/scale_state.h"
#include "services/u1_service.h"

#include <Arduino.h>

#include "app/app_state.h"
#include "app_config.h"
#include "hardware/i2c_scan.h"
#include "hardware/sd_logger.h"
#include "services/backend.h"
#include "services/device_name.h"
#include "services/diagnostics.h"
#include "services/mdns_service.h"
#include "services/partition_layout.h"
#include "hardware/flash_log.h"
#include "services/wifi_manager.h"
#include "services/user_options.h"
#include "ui/weight_format.h"
#include "ui/signature.h"
#if FHS_SIGNATURE_ENABLED
#include "services/edition_spools.h"
#include "services/filament_color_edit.h"
#endif
#include "web/web_access.h"
#include "web/web_shell.h"
// Last on purpose: T() is a macro and ArduinoJson uses T as a template
// parameter, so lang.h has to come after anything that pulls it in.
#include "lang.h"

static const char* label() { return T(STR_W_NAV_STATUS); }

#if FHS_SIGNATURE_ENABLED
static void dashboardStatus(JsonObject data) {
  const bool sensor=Spectrum::reading().present;
  const bool calibrated=Color::calibrated();
  const auto& measured=Color::lastMeasurement();
  data["sensor"]=editionText(sensor ? "Ready" : "Unavailable");
  data["calibration"]=editionText(calibrated ? "Valid" : "Required");
  const bool hasColor=sensor && calibrated && measured.result.id &&
    measured.calibration.profile==Color::profile() && FilamentColorEdit::validHex(measured.result.hex);
  data["color"]=hasColor ? measured.result.hex : "";
  if (!hasColor)
    data["colorStatus"]=editionText(!sensor ? "Sensor unavailable" :
      !calibrated ? "Required" : "No measurement yet");
  data["wifi"]=editionText(wifi_ok ? "Connected" : "Offline");
  data["nfc"]=editionText(nfc_ok ? "Ready" : "Unavailable");
  data["manager"]=editionText(wifi_ok && sm_reachable ? "Connected" : "Offline");
  const auto onPad=editionSpoolPad();
  if (!wifi_ok || !sm_reachable) data["spoolStatus"]=editionText("Spoolman unavailable.");
  else if (millis()-onPad.updated<=1000 && sm_found && !sm_archived &&
      onPad.spool>0 && onPad.spool==sm_id && onPad.filament==sm_filament_id) {
    auto spool=data["spool"].to<JsonObject>();
    spool["id"]=sm_id;
    spool["name"]=sm_filament_name;
    spool["vendor"]=sm_vendor_g;
    spool["material"]=sm_material_global;
    spool["color"]=FilamentColorEdit::validHex(sm_color_global) ? sm_color_global : "";
    if (sm_remaining>=0) spool["remaining"]=sm_remaining;
    if (onPad.calibrated && onPad.stable && onPad.weightSpool==sm_id && sm_tare_source) {
      const float net=std::max(0.0f,onPad.gross-sm_spool_weight);
      spool["net"]=net;
      if (sm_remaining>=0) spool["difference"]=net-sm_remaining;
    }
    if (sm_total>0 && sm_remaining>=0) spool["percent"]=100*sm_remaining/sm_total;
  } else data["spoolStatus"]=editionText("No recognized spool");
  const auto& state=U1::snapshot();
  const bool enabled=U1::settings().enabled;
  const bool expired=state.hasData && millis()-state.updatedAt>U1::staleMs;
  const bool online=enabled && wifi_ok && state.hasData && !expired && state.printer==U1::Link::Online;
  const bool offline=!wifi_ok || expired || (!state.hasData && state.printer==U1::Link::Offline);
  data["u1State"]=!enabled ? "disabled" : online ? "online" : offline ? "offline" : "checking";
  data["u1"]=editionText(!enabled ? "Integration disabled" : online ?
    (state.state[0] ? state.state : "Online") : offline ? "Offline" :
    state.hasData ? "Checking" : U1::linkText(state.printer));
  data["u1InventoryOnline"]=wifi_ok && state.inventory==U1::Link::Online;
  if (enabled && state.hasData) {
    auto heads=data["heads"].to<JsonArray>();
    for (int i=0;i<U1::channelCount;++i) {
      const auto& ch=state.channel[i];
      auto head=heads.add<JsonObject>();
      char tools[12];
      U1::formatTools(ch.logicalMask,tools);
      head["spool"]=ch.spoolId;
      head["tools"]=String(tools);
      head["active"]=state.active==i;
      head["details"]=ch.archived ? "archived" : ch.metadata ? "ready" : "pending";
      if (ch.metadata && !ch.archived) {
        head["name"]=ch.name;
        head["color"]=FilamentColorEdit::validHex(ch.color) ? ch.color : "";
        if (ch.hasWeight) head["weight"]=ch.grams;
      }
    }
  }
}
#endif

static String uptimeStr() {
  uint32_t s = millis() / 1000UL;
  uint32_t d = s / 86400UL; s %= 86400UL;
  uint32_t h = s / 3600UL;  s %= 3600UL;
  uint32_t m = s / 60UL;
  char b[32];
  if (d)      snprintf(b, sizeof(b), "%lud %luh %lum", (unsigned long)d, (unsigned long)h, (unsigned long)m);
  else if (h) snprintf(b, sizeof(b), "%luh %lum", (unsigned long)h, (unsigned long)m);
  else        snprintf(b, sizeof(b), "%lum", (unsigned long)m);
  return String(b);
}

static const char* rssiWord(int r) {
  if (r >= SIGNAL_BARS_4_DBM) return "excellent";
  if (r >= SIGNAL_BARS_3_DBM) return "good";
  if (r >= SIGNAL_BARS_2_DBM) return "fair";
  return "weak";
}

static String statusJson() {
  String j = "{";
  j += "\"version\":\"" + jsonEsc(FW_VERSION) + "\"";
  j += ",\"uptime\":\"" + uptimeStr() + "\"";
  j += ",\"wifi\":" + String(wifi_ok ? "true" : "false");
  j += ",\"ssid\":\"" + jsonEsc(cfg_wifi_ssid) + "\"";
  if (wifi_ok) {
    const int r = wifiManagerRSSI();
    j += ",\"rssi\":" + String(r);
    j += ",\"rssiWord\":\"" + String(rssiWord(r)) + "\"";
    j += ",\"ip\":\"" + wifiManagerLocalIP().toString() + "\"";
    j += ",\"name\":\"" + jsonEsc(deviceFqdn()) + "\"";
    j += ",\"gw\":\"" + wifiManagerGatewayIP().toString() + "\"";
    j += ",\"dns\":\"" + wifiManagerDNSIP().toString() + "\"";
  }
  j += ",\"backend\":\"" + jsonEsc(backendName()) + "\"";
  j += ",\"backendUrl\":\"" + jsonEsc(backendBaseUrl()) + "\"";
  j += ",\"backendOk\":" + String(sm_reachable ? "true" : "false");
  // Whether one is fitted at all comes first: without it a false "scale"
  // reads as a fault on a device that was built without one on purpose.
  j += ",\"scaleFitted\":" + String(g_scale_fitted ? "true" : "false");
  j += ",\"scale\":" + String(scl_ok ? "true" : "false");
  j += ",\"scaleReady\":" + String(scaleHasCalibratedReading() ? "true" : "false");
  {
    // Read straight out of the loop task, which is also the task that
    // serves this request - handleOtaServerClient() runs from appLoop(),
    // so the value cannot be torn.
    char w[24];
    if (scaleHasCalibratedReading()) fmtG(w, sizeof(w), scale_weight_g);
    else snprintf(w, sizeof(w), "---");
    j += ",\"weight\":\"" + jsonEsc(w) + "\"";
  }
  j += ",\"nfc\":" + String(nfc_ok ? "true" : "false");
  j += ",\"i2c\":\"" + jsonEsc(i2cScanLast()) + "\"";
  {
    // Two forms on purpose. "diag" is the code, always English, for whoever is
    // reading a paste of this JSON in a support thread; "diagText" is what the
    // row on the page says, in the language the device is set to.
    const DiagCode dc = diagnosticsCurrent();
    j += ",\"diag\":\"" + jsonEsc(diagName(dc)) + "\"";
    j += ",\"diagText\":\"" +
         jsonEsc(dc == DIAG_NONE ? T(STR_W_S_DIAG_OK) : T(diagTitleString(dc))) + "\"";
  }
  j += ",\"sd\":" + String(sd_available ? "true" : "false");
  j += ",\"scans\":" + String(scan_count);
  j += ",\"config\":" + String(webConfigEnabled() ? "true" : "false");
  j += ",\"maint\":" + String(webMaintenanceEnabled() ? "true" : "false");
  j += ",\"creds\":" + String((backendIsFilaMan()||backendIsBamBuddy()) ? "true" : "false");
  j += ",\"filaman\":" + String(backendIsFilaMan() ? "true" : "false");
  j += ",\"fmKey\":" + String(filamanApiKey()[0] ? "true" : "false");
  j += ",\"fmToken\":" + String(filamanDeviceToken()[0] ? "true" : "false");
#if FHS_SIGNATURE_ENABLED
  JsonDocument dashboard;
  dashboardStatus(dashboard.to<JsonObject>());
  if (!dashboard.overflowed()) {
    // ArduinoJson clears its Arduino String destination before writing.
    String nested;
    const size_t size=measureJson(dashboard);
    if (serializeJson(dashboard,nested)==size && nested.length()==size &&
        j.reserve(j.length()+size+sizeof(",\"dashboard\":}"))) {
      j += ",\"dashboard\":";
      j += nested;
    }
  }
#endif
  j += "}";
  return j;
}

// A pill rather than the word on its own: state reads as a shape before it
// reads as text, which is what a status page is for.
static String pill(bool good, int good_id, int bad_id, bool warn_when_bad = false) {
  String s = F("<span class='pill ");
  s += good ? F("ok'>") : (warn_when_bad ? F("wr'>") : F("bd'>"));
  s += T(good ? good_id : bad_id);
  s += F("</span>");
  return s;
}

static String row(const String &k, const String &v, bool mono = false) {
  String s = F("<div class='row'><span class='k'>");
  s += k;
  s += mono ? F("</span><span class='v mono'>") : F("</span><span class='v'>");
  s += v;
  s += F("</span></div>");
  return s;
}

static String uptimeText() {
  uint32_t s = millis() / 1000UL;
  uint32_t d = s / 86400UL; s %= 86400UL;
  uint32_t h = s / 3600UL;  s %= 3600UL;
  uint32_t m = s / 60UL;
  char b[40];
  if (d)      snprintf(b, sizeof(b), "%lu d %lu h", (unsigned long)d, (unsigned long)h);
  else if (h) snprintf(b, sizeof(b), "%lu h %lu min", (unsigned long)h, (unsigned long)m);
  else        snprintf(b, sizeof(b), "%lu min", (unsigned long)m);
  return String(b);
}

// Four bars instead of a number nobody converts in their head. The number is
// still there, quietly, for whoever wants it.
static String signalBars() {
  const int r = wifiManagerRSSI();
  const int bars = (r >= SIGNAL_BARS_4_DBM) ? 4 : (r >= SIGNAL_BARS_3_DBM) ? 3
                 : (r >= SIGNAL_BARS_2_DBM) ? 2 : 1;
  String s = F("<span class='sig'>");
  for (int i = 1; i <= 4; i++) {
    s += F("<i style='background:");
    s += (i <= bars) ? (bars >= 3 ? F("var(--accent)") : F("var(--warn)")) : F("var(--ink-4)");
    s += F("'></i>");
  }
  s += F("</span><em>");
  s += String(r);
  s += F(" dBm</em>");
  return s;
}

#if FHS_SIGNATURE_ENABLED
static void dashboardMetric(String& h, const char* label, const char* value,
                            bool good, const char* id = nullptr) {
  h += F("<div class='metric'><dt>");
  h += label;
  h += F("</dt><dd");
  if (id) h += String(" id='") + id + "'";
  h += good ? F(">") : F(" data-tone='quiet'>");
  h += htmlEsc(value);
  h += F("</dd></div>");
}
#endif

static String body() {
  String h;
  h.reserve(6600);
#if FHS_SIGNATURE_ENABLED
  h += F("<h1 class='section-title'>Dashboard</h1><dl id='dash-overview' class='metric-strip");
  if (g_scale_fitted) h += F(" with-scale");
  h += F("'>");
  if (g_scale_fitted) {
    char weight[24]="—";
    if (scaleHasCalibratedReading()) fmtG(weight,sizeof(weight),scale_weight_g);
    dashboardMetric(h,editionText("Weight on scale"),weight,scl_ok,"wt");
  }
  dashboardMetric(h,"AS7341","—",false,"dash-sensor");
  dashboardMetric(h,editionText("Last color"),"—",false,"dash-color");
  dashboardMetric(h,editionText("Optical Calibration"),"—",false,"dash-calibration");
  dashboardMetric(h,T(STR_W_R_WIFI),editionText(wifi_ok?"Connected":"Offline"),wifi_ok,"dash-wifi");
  dashboardMetric(h,editionText("NFC reader"),editionText(nfc_ok?"Ready":"Unavailable"),nfc_ok,"dash-nfc");
  dashboardMetric(h,backendName(),editionText(sm_reachable?"Connected":"Offline"),sm_reachable,"dash-manager");
  h += F("</dl><p id='dash-poll-status' class='note' role='status' hidden>");
  h += editionText("Status unavailable");
  h += F("</p><section class='card'><h2>"); h+=editionText("Current spool");
  h += F("</h2><p id='dash-spool' role='status'>—</p><dl id='dash-weights' class='metric-strip' hidden></dl></section>"
         "<section class='card'><h2>Snapmaker U1</h2><p id='dash-u1' role='status'>—</p>"
         "<div id='dash-heads' class='metric-strip'></div></section><details class='card'><summary>");
  h+=editionText("Technical information");
  h+=F("</summary>");
#endif
#if defined(FILAMENT_HUB_U1) && !FHS_SIGNATURE_ENABLED
  if (U1::settings().enabled) {
    h += F("<section class='card'><h2>Snapmaker U1</h2><p id='dash-u1' role='status'>Connecting…</p></section>"
           "<script>(()=>{const el=document.getElementById('dash-u1');async function refresh(){"
           "try{const r=await fetch('/api/u1/status',{cache:'no-store'});if(!r.ok)throw Error();"
           "const s=await r.json();const tr=window.fhsLocale||String;"
           "el.textContent=s.enabled?['U1 '+tr(s.printer),tr(s.state||'—'),"
           "'Spoolman '+tr(s.inventory),s.stale?tr('Stale'):''].filter(Boolean).join(' | '):'';"
           "el.closest('section').hidden=!s.enabled;}catch{el.textContent='Status unavailable';}"
           "setTimeout(refresh,4000);}refresh();})();</script>");
  }
#endif
  h += F("<div class='grid g3'>");

  // ---- network ----------------------------------------------------------
  h += F("<div class='card'><h2>");
  h += T(STR_W_C_NETWORK);
  h += F("</h2><div class='rows'>");
  if (wifi_ok) {
    h += row(T(STR_W_R_WIFI), htmlEsc(cfg_wifi_ssid) + signalBars());
    h += row(T(STR_W_R_ADDRESS), wifiManagerLocalIP().toString(), true);
    // Both names when both apply: the DNS name is the one the network
    // serves, the mDNS name the one that works without it.
    if (deviceDomain()[0] || mdnsRunning()) h += row(T(STR_W_R_NAME), deviceFqdn(), true);
    if (deviceDomain()[0] && mdnsRunning()) {
      char m[DEVICE_FQDN_MAX + 1];
      deviceMdnsName(m, sizeof(m));
      h += row(T(STR_W_R_MDNS), m, true);
    }
    h += row(T(STR_W_R_GATEWAY), wifiManagerGatewayIP().toString(), true);
  } else {
    h += row(T(STR_W_R_WIFI), String(F("<span class='pill bd'>")) + T(STR_W_S_NOWIFI) + "</span>");
  }
  // With the network, not the hardware: it is how long this connection has
  // been standing, and it fills a card that had four rows beside eight.
  h += row(T(STR_W_R_UPTIME), uptimeText());
  h += F("</div></div>");

  // ---- hardware ---------------------------------------------------------
  h += F("<div class='card'><h2>");
  h += T(STR_W_C_HARDWARE);
  h += F("</h2><div class='rows'>");
  if (!g_scale_fitted) {
    // No pill. A pill is a verdict on something that should be working, and
    // there is nothing here to work - so this is quiet text on --ink-soft,
    // the same voice the page uses elsewhere for an aside. The weight row
    // goes with it: there is no number to keep current.
    String v = F("<em>");
    v += T(STR_W_S_SCALE_OFF);
    v += F("</em>");
    h += row(T(STR_W_R_SCALE), v);
  } else {
    h += row(T(STR_W_R_SCALE), pill(scl_ok, STR_W_S_READY, STR_W_S_MISSING));
#if !FHS_SIGNATURE_ENABLED
    // Server rendered once so the page is right before any script runs,
    // then kept current by the poll below.
    char w[24];
    if (scaleHasCalibratedReading()) fmtG(w, sizeof(w), scale_weight_g);
    else             strncpy(w, "---", sizeof(w));
    h += F("<div class='row'><span class='k'>");
    h += T(STR_W_R_WEIGHT);
    h += F("</span><span class='v' id='wt'>");
    h += w;
    h += F("</span></div>");
#endif
  }
  h += row(T(STR_W_R_NFC),   pill(nfc_ok, STR_W_S_READY, STR_W_S_MISSING));
  // What answers on the external bus, in the words the boot log uses. Both
  // rows above say "missing" for a chip that is broken, unpowered or wired to
  // the wrong pin; this one says whether anything is there at all.
  {
    h += F("<div class='row'><span class='k'>");
    h += T(STR_W_R_I2C);
    h += F("</span><span class='v mono' id='i2c'>");
    h += i2cScanLast();
    h += F("</span></div>");
  }
  // What the device would say to its owner if they were standing in front of
  // it. Support runs through this page as often as through the panel, and a
  // screenshot of it should carry the finding rather than only the symptoms
  // that led to it.
  {
    const DiagCode dc = diagnosticsCurrent();
    h += F("<div class='row'><span class='k'>");
    h += T(STR_W_R_DIAG);
    h += F("</span><span class='v' id='diag'>");
    h += (dc == DIAG_NONE) ? String(T(STR_W_S_DIAG_OK)) : String(T(diagTitleString(dc)));
    h += F("</span></div>");
  }
#ifdef FILAMENT_HUB_U1
  h += row(T(STR_W_R_SD), sd_available ? pill(true, STR_W_S_READY, STR_W_S_MISSING) :
                                       String(F("<span class='pill'>")) + editionText("Not installed") + "</span>");
#else
  h += row(T(STR_W_R_SD), pill(sd_available, STR_W_S_READY, STR_W_S_MISSING, true));
#endif
  // The flash, in plain words: whether this device still runs on the old
  // partition table. Rows in this card rather than a card of their own, which
  // would leave one card alone in the second row on a three column screen.
  {
    const PartitionLayout &pl = partitionLayout();
    char a[64], b[16], c[16];
    // The pill alone: the slot size stands in the firmware row right below.
    h += row(T(STR_W_R_LAYOUT), pill(pl.current, STR_W_S_LAYOUT_NEW, STR_W_S_LAYOUT_OLD, true));
    snprintf(b, sizeof(b), "%.1f", pl.app_used_bytes / 1048576.0);
    snprintf(c, sizeof(c), "%.1f", pl.app_slot_bytes / 1048576.0);
    snprintf(a, sizeof(a), T(STR_W_S_MB_OF), b, c);
    h += row(T(STR_W_R_FIRMWARE), htmlEsc(a));
    if (pl.data_bytes && flashLogAvailable()) {
      // What the log uses of the whole area. Its own capacity (0.5 MB) read
      // as the size of the data area, which is 3.9 MB on the current table.
      snprintf(b, sizeof(b), "%.1f", flashLogUsedBytes() / 1048576.0);
      snprintf(c, sizeof(c), "%.1f", pl.data_bytes / 1048576.0);
      snprintf(a, sizeof(a), T(STR_W_S_MB_OF), b, c);
      h += row(T(STR_W_R_DATA_AREA), htmlEsc(a));
    } else if (pl.data_bytes) {
      snprintf(b, sizeof(b), "%.1f", pl.data_bytes / 1048576.0);
      snprintf(a, sizeof(a), T(STR_W_S_DATA_UNUSED), b);
      h += row(T(STR_W_R_DATA_AREA), htmlEsc(a));
    } else {
      h += row(T(STR_W_R_DATA_AREA), htmlEsc(T(STR_W_S_NONE)));
    }
    h += row(T(STR_W_R_COREDUMP), pill(pl.has_coredump, STR_W_S_YES, STR_W_S_NO));
    if (!pl.current && FLASHER_HAS_CURRENT_LAYOUT) {
      // A block of its own with air around it: inline, it sat on the last row
      // and on the rescan button below.
      h += F("<p class='hint' style='margin:14px 0 18px;line-height:1.6'>");
      h += T(STR_W_S_LAYOUT_OLD_HINT);
#ifndef FILAMENT_HUB_U1
      h += F(" <a href='" FLASHER_URL "' target='_blank' rel='noopener' style='color:var(--accent)'>");
      h += T(STR_PART_HINT_QR);
      h += F(" &#8599;</a>");
#endif
      h += F("</p>");
    }
  }
  // The rescan holds the I2C bus for a moment, so it sits behind the config
  // gate now; the button is only offered where the request would get through.
  if (webGateOpen(GATE_CONFIG)) {
    h += F("<button class='quiet' id='i2cbtn'>");
    h += T(STR_W_RESCAN);
    h += F("</button>");
  }
  h += F("</div></div>");

  // ---- inventory --------------------------------------------------------
  h += F("<div class='card w2'><h2>");
  h += T(STR_W_C_INVENTORY);
  h += F("</h2><div class='rows'>");
  h += row(T(STR_W_R_BACKEND), backendName());
  h += row(T(STR_W_R_ADDRESS), htmlEsc(backendBaseUrl()), true);
  h += row(T(STR_W_R_REACHABLE), pill(sm_reachable, STR_W_S_YES, STR_W_S_NO));
  h += row(T(STR_W_R_SCANS), String(scan_count));
  h += F("</div></div>");

  // ---- access -----------------------------------------------------------
  // Not a second navigation - the tabs already do that. This says which
  // sections are actually being served, which the tabs cannot show.
  h += F("<div class='card wide'><h2>");
  h += T(STR_W_C_ACCESS);
  h += F("</h2><div class='rows'>");
  h += row(T(STR_W_NAV_SETTINGS), pill(webConfigEnabled(), STR_W_S_ON, STR_W_S_OFF, true));
  // Named for what it opens. "Device" said nothing about firmware, logs and
  // tags being behind this one switch.
  h += row(T(STR_W_R_MAINT_GATE), pill(webMaintenanceEnabled(), STR_W_S_ON, STR_W_S_OFF, true));
  h += row(T(STR_W_R_PASSWORD),   pill(webHasPassword(), STR_W_S_SET, STR_W_S_NOTSET, true));
  h += F("</div><p class='note'>");
  h += T(STR_W_ACCESS_NOTE);
  h += F(" <b>");
  h += T(STR_W_OFF_PATH);
  h += F("</b>.</p>");
  if (!webHasPassword()) {
    // Said where the switches are shown, because that is the moment someone
    // turns a writing gate on and should know what it opens.
    h += F("<p class='note'>");
    h += T(STR_W_PASS_NOTE);
    h += F(" <b>");
    h += T(STR_W_OFF_PATH);
    h += F("</b>.</p>");
  }
  h += F("</div>");

  // ---- device -----------------------------------------------------------
  h += F("<div class='card wide'><h2>");
  h += T(STR_W_C_DEVICE);
  h += F("</h2><button class='quiet' onclick='doRestart()'>");
  h += T(STR_W_RESTART);
  h += F("</button><p class='note'>");
  h += T(STR_W_RESTART_NOTE);
  h += F("</p></div></div>");
#if FHS_SIGNATURE_ENABLED
  h += F("</details><script>(()=>{const words={empty:");
  h += jsStr(editionText("No recognized spool"));
  h += F(",remaining:"); h += jsStr(editionText("Remaining in Spoolman"));
  h += F(",net:"); h += jsStr(editionText("Net weight"));
  h += F(",difference:"); h += jsStr(editionText("Weight difference"));
  h += F(",last:"); h += jsStr(editionText("Last known data"));
  h += F(",offline:"); h += jsStr(editionText("Offline"));
  h += F(",checking:"); h += jsStr(editionText("Checking"));
  h += F(",unassigned:"); h += jsStr(editionText("Unassigned"));
  h += F(R"JS(};const id=name=>document.getElementById('dash-'+name);
    const format=new Intl.NumberFormat(document.documentElement.lang,{maximumFractionDigits:1});
    const value=(n,unit)=>Number.isFinite(n)?format.format(n)+' '+unit:'—';
    const swatch=hex=>{
      if(!/^[a-f0-9]{6}$/i.test(hex||''))return '';
      const chip=document.createElement('span');chip.className='dash-swatch';
      chip.style.backgroundColor='#'+hex;chip.setAttribute('aria-hidden','true');return chip;
    };
    const metric=(k,v)=>{
      const card=document.createElement('div');card.className='metric';
      const title=document.createElement('dt'),reading=document.createElement('dd');
      title.textContent=k;reading.textContent=v;card.append(title,reading);return card;
    };
    const headCards=[];
    let lastFrame=[], lastOnline=0;
    const complete=heads=>Array.isArray(heads)&&heads.length===4&&heads.every(head=>
      head&&Number.isInteger(head.spool)&&head.spool>=0&&typeof head.tools==='string'&&
      typeof head.active==='boolean'&&['pending','ready','archived'].includes(head.details)&&
      (head.details!=='ready'||(typeof head.name==='string'&&typeof head.color==='string'&&
        (head.weight===undefined||Number.isFinite(head.weight)))));
    const u1Status=(text,stale)=>{
      const label=text+(stale&&lastFrame.length?' · '+words.last:'');
      if(id('u1').textContent!==label)id('u1').textContent=label;
      if(id('heads').dataset.stale!==String(stale))id('heads').dataset.stale=String(stale);
    };
    const drawHeads=d=>{
      if(d.u1State==='disabled'){
        if(headCards.length)id('heads').replaceChildren();
        headCards.length=lastFrame.length=0;
        lastOnline=0;
        u1Status(d.u1,false);
        return;
      }
      const online=d.u1State==='online';
      const valid=complete(d.heads);
      if(online&&valid)lastOnline=Date.now();
      if(valid&&(online||!lastFrame.length)){
        lastFrame=d.heads.map((head,index)=>{
          const previous=lastFrame[index];
          const keep=head.spool>0&&head.details==='pending'&&previous?.spool===head.spool;
          const source=keep?previous:head;
          const show=head.spool>0&&head.details!=='archived';
          const entry={spool:head.spool,tools:head.tools||previous?.tools||'',active:head.active,
            name:show?source.name||'':'',color:show?source.color||'':'',
            weight:show&&Number.isFinite(source.weight)?source.weight:null,
            cached:show&&(keep||(!d.u1InventoryOnline&&head.details==='ready'))};
          const key=JSON.stringify(entry);
          let card=headCards[index];
          if(!card){
            card=document.createElement('article');
            card.className='metric';
            headCards[index]=card;
            id('heads').append(card);
          }
          if(card.dataset.value!==key){
            card.dataset.value=key;
            card.classList.toggle('dash-active',entry.active);
            const title=document.createElement('strong');
            title.textContent='E'+index+' · '+(entry.tools||'—');
            const info=document.createElement('div');
            info.append(swatch(entry.color),entry.name||(entry.spool?'#'+entry.spool:words.unassigned));
            const weight=document.createElement('small');
            weight.textContent=value(entry.weight,'g')+(entry.cached?' · '+words.last:'');
            card.replaceChildren(title,info,weight);
          }
          return entry;
        });
      }
      const expired=lastOnline&&Date.now()-lastOnline>9000;
      u1Status(online&&!valid?(expired?words.offline:words.checking):d.u1,
        !online||!valid);
    };
    window.fhsDashboardPollFailed=()=>{
      if(lastOnline&&Date.now()-lastOnline>9000)u1Status(words.offline,true);
    };
    window.drawFhsDashboard=d=>{
      for(const field of ['sensor','calibration','wifi','nfc','manager'])id(field).textContent=d[field]||'—';
      id('color').replaceChildren(swatch(d.color),d.color?'#'+d.color:(d.colorStatus||'—'));
      const s=d.spool,w=id('weights');
      id('spool').replaceChildren(s?swatch(s.color):'',s?
        ['#'+s.id,s.vendor,s.material,s.name].filter(Boolean).join(' · '):(d.spoolStatus||words.empty));
      w.hidden=!s;
      w.replaceChildren(...(s?[metric(words.remaining,value(s.remaining,'g')),metric(words.net,value(s.net,'g')),
        metric(words.difference,value(s.difference,'g')),metric('%',value(s.percent,'%'))]:[]));
      drawHeads(d);
    };})();</script>)JS");
#endif

  h += webShellRestartUi();

  // Two seconds, and only while the tab is in front. A status page left
  // open in a background tab would otherwise poll the scale all day for
  // nobody. Names are prefixed so nothing collides with the restart
  // overlay above - a duplicate const kills both blocks at parse time.
  h += F("<script>"
         "let wtPoll=null;"
         "function wtTick(){if(document.hidden||wtPoll)return;"
         "const c=new AbortController();wtPoll=c;let timedOut=false;"
         "const timeout=setTimeout(()=>{timedOut=true;c.abort();},6000);"
         "fetch('/status.json',{cache:'no-store',signal:c.signal}).then(r=>{if(!r.ok)throw Error();return r.json();}).then(d=>{"
         "if(document.hidden||c.signal.aborted)return;"
         "const e=document.getElementById('wt');"
         "if(e)e.textContent=d.scaleReady?d.weight:'---';"
#if FHS_SIGNATURE_ENABLED
         "if(!d.dashboard)throw Error('Missing Dashboard status');"
         "window.drawFhsDashboard(d.dashboard);"
         "document.getElementById('dash-poll-status').hidden=true;"
#endif
         "const q=document.getElementById('i2c');"
         "if(q&&d.i2c)q.textContent=d.i2c;"
         "const g=document.getElementById('diag');"
         "if(g&&d.diagText)g.textContent=d.diagText;"
         "}).catch(error=>{"
#if FHS_SIGNATURE_ENABLED
         "if(!document.hidden&&(!c.signal.aborted||timedOut)){"
         "document.getElementById('dash-poll-status').hidden=false;"
         "window.fhsDashboardPollFailed();console.warn('Dashboard status:',error);}"
#endif
         "}).finally(()=>{clearTimeout(timeout);wtPoll=null;});}"
         "setInterval(wtTick,2000);"
         "wtTick();"
         "document.addEventListener('visibilitychange',()=>{if(document.hidden)wtPoll?.abort();else wtTick();});"
         "window.addEventListener('pagehide',()=>wtPoll?.abort());"
         "const i2cB=document.getElementById('i2cbtn');"
         "if(i2cB)i2cB.addEventListener('click',()=>{"
         "i2cB.disabled=true;"
         "fetch('/api/i2cscan',{method:'POST',cache:'no-store'})"
         ".then(r=>r.json()).then(d=>{"
         "const e=document.getElementById('i2c');"
         "if(e)e.textContent=d.i2c;"
         "}).catch(()=>{}).then(()=>{i2cB.disabled=false;});"
         "});"
         "</script>");
  return h;
}

static void routes(WebServer &srv) {
  // Restarting is not destructive - settings live in NVS - but it is still a
  // remote action, so it sits behind a gate rather than being exposed
  // whenever the landing page is reachable.
  srv.on("/api/restart", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_MAINT, T(STR_W_C_DEVICE))) return;
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
    Color::cancel();
    Spectrum::cancel();
#endif
    logSD("Reboot: requested from web UI");
    srv.send(200, "application/json", "{\"ok\":true}");
    delay(400);            // let the response actually leave before the reset
    ESP.restart();
  });

  // Probing 112 addresses costs about 10 ms of bus time that the reader and
  // the ADC have to wait through, so it happens when someone asks rather than
  // on every poll of the page. It runs in the loop task - the same task that
  // owns I2C_EXT - because handleOtaServerClient() is called from appLoop().
  srv.on("/api/i2cscan", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_CONFIG, T(STR_W_NAV_STATUS))) return;
    i2cScanRefresh(I2C_EXT);
    logSDf("I2C_EXT rescan: %s", i2cScanLast());
    srv.send(200, "application/json",
             String("{\"i2c\":\"") + jsonEsc(i2cScanLast()) + "\"}");
  });

  // Polled by the restart overlay, which needs an answer the moment the
  // device is back. Kept as JSON rather than folded into the page.
  srv.on("/status.json", HTTP_GET, [&srv]() {
    if (!webRequire(srv, GATE_OPEN, T(STR_W_NAV_STATUS))) return;
    srv.send(200, "application/json", statusJson());
  });
}

extern const WebPage PAGE_STATUS;
const WebPage PAGE_STATUS = {
  "/", label, GATE_OPEN, nullptr,
  body, routes
};
