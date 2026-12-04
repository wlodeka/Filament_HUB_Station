#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include "web/web_pages.h"
#include "web/web_server.h"
#include "web/web_shell.h"

#include "app/app_state.h"
#include "hardware/as7341.h"
#include "services/backend_job.h"
#include "services/config_backup.h"
#include "services/optical_color.h"
#include "services/tag_write.h"
#include "services/u1_service.h"
#include <esp_random.h>

#include "lang.h"

namespace {
const char* l10n(const char* en, const char* pl) { return g_lang==LANG_PL ? pl : en; }
const char* label() { return l10n("Backup & Restore","Kopia zapasowa"); }
struct SectionName { const char* id; const char* en; const char* pl; };
constexpr SectionName sectionNames[]={
  {"device","Device","Urządzenie"}, {"scale","Scale calibration","Kalibracja wagi"},
  {"optical","Optics and HSV","Optyka i HSV"}, {"nfc","NFC","NFC"},
  {"managers","Filament managers","Menedżery filamentów"}, {"u1","Snapmaker U1","Snapmaker U1"},
  {"drying","Drying reminders","Przypomnienia o suszeniu"}, {"interface","Display, audio and language","Ekran, dźwięk i język"}
};

String incoming;
JsonDocument proposal;
IPAddress owner;
uint32_t token=0, expires=0;
bool receive=false, complete=false;

bool require(WebServer& s) {
  if (!webRequire(s,GATE_MAINT,label())) return false;
  if (webHasPassword()) return true;
  s.send(403,"text/plain; charset=utf-8",l10n(
    "Set a WebPanel password on the display before using backup or restore.",
    "Przed użyciem kopii zapasowej ustaw hasło WebPanelu na wyświetlaczu."));
  return false;
}

bool visible(lv_obj_t* screen) { return screen && !lv_obj_has_flag(screen,LV_OBJ_FLAG_HIDDEN); }
bool busy() {
  return otaWebUploadActive() || Color::busy() || Color::calibrating() || Spectrum::reading().busy ||
         U1::assigning() || backendJobState()!=BJS_IDLE || tagRemotePayloadPending() ||
         !strcmp(tagWriteState(),"pending") || visible(scr_tagwrite) || visible(scr_factor) ||
         visible(scr_cal_reminder);
}

const char* resultText() {
  switch (ConfigBackup::outcome()) {
    case ConfigBackup::Outcome::Pending:
      return l10n("Restore pending restart.","Oczekiwanie na restart w celu przywrócenia.");
    case ConfigBackup::Outcome::Restored:
      return l10n("The selected configuration was restored.","Przywrócono wybraną konfigurację.");
    case ConfigBackup::Outcome::Reverted:
      return l10n("Restore did not complete. The previous configuration was kept.",
                  "Przywracanie nie zostało zakończone. Zachowano poprzednią konfigurację.");
    default: return "";
  }
}

String body() {
  String h=F("<h1 class='section-title'>");
  h+=label();
  h+=F("</h1><p id='backup-last' role='status'>");
  h+=resultText();
  h+=F("</p><div class='grid'><section class='card'><h2>");
  h+=l10n("Export settings","Eksport ustawień");
  h+=F("</h2><p>");
  h+=l10n("Contains supported settings and calibrations. Passwords, keys and tokens are excluded.",
          "Zawiera obsługiwane ustawienia i kalibracje. Hasła, klucze i tokeny są pomijane.");
  h+=F("</p><a class='backup-download' href='/api/backup'>");
  h+=l10n("Download JSON","Pobierz JSON");
  h+=F("</a></section><section class='card'><h2>");
  h+=l10n("Restore settings","Przywracanie ustawień");
  h+=F("</h2><p>");
  h+=l10n("Restore scale and optical calibration only to the same physical setup and geometry.",
          "Przywracaj kalibrację wagi i optyki tylko w tym samym układzie pomiarowym i przy tej samej geometrii.");
  h+=F("</p><label for='backup-file'>");
  h+=l10n("Configuration file (JSON)","Plik konfiguracji (JSON)");
  h+=F("</label><input id='backup-file' type='file' accept='.json,application/json'><div class='inrow'>"
       "<button id='backup-validate'>");
  h+=l10n("Validate file","Sprawdź plik");
  h+=F("</button><button id='backup-restore' class='danger' disabled>");
  h+=l10n("Restore selected sections","Przywróć wybrane sekcje");
  h+=F("</button></div><div id='backup-sections'></div><p id='backup-status' role='status'></p>"
       "</section></div><script>(()=>{const strings={invalid:");
  h+=jsStr(l10n("Select a JSON file up to 8 KiB.","Wybierz plik JSON o rozmiarze do 8 KiB."));
  h+=F(",ready:");
  h+=jsStr(l10n("File validated. Choose what to restore.","Plik poprawny. Wybierz sekcje do przywrócenia."));
  h+=F(",ask:");
  h+=jsStr(l10n("Restore the selected sections and restart?", "Przywrócić wybrane sekcje i ponownie uruchomić urządzenie?"));
  h+=F(",confirm:");
  h+=jsStr(l10n("Restore and restart","Przywróć i uruchom ponownie"));
  h+=F(",wait:");
  h+=jsStr(l10n("Configuration queued. The device is restarting. Reopen this page to see the result.",
                "Przyjęto konfigurację. Urządzenie uruchamia się ponownie. Otwórz tę stronę, aby sprawdzić wynik."));
  h+=F(",fail:");
  h+=jsStr(l10n("Could not contact the device.","Brak połączenia z urządzeniem."));
  h+=F(R"JS(};
    const el=id=>document.getElementById('backup-'+id);
    const file=el('file'), groups=el('sections'), status=el('status');
    let token=0;
    const reset=()=>{token=0;groups.replaceChildren();el('restore').disabled=true;};
    file.addEventListener('change',()=>{reset();status.textContent='';});
    el('validate').onclick=async()=>{
      reset();
      const current=file.files[0];
      if(!current||!current.size||current.size>8192){status.textContent=strings.invalid;return;}
      el('validate').disabled=true;
      try{
        const reply=await fetch('/api/backup/validate',{method:'POST',
          headers:{'Content-Type':'application/json'},body:current});
        if(file.files[0]!==current)return;
        if(!reply.ok){status.textContent=await reply.text();return;}
        const result=await reply.json();
        token=result.token;
        for(const [id,title] of Object.entries(result.sections)){
          const label=document.createElement('label');
          const box=document.createElement('input');
          box.type='checkbox';box.value=id;box.checked=true;
          box.onchange=()=>{el('restore').disabled=!groups.querySelector(':checked');};
          label.className='check';label.append(box,' '+title);groups.append(label);
        }
        status.textContent=strings.ready;el('restore').disabled=false;
      }catch{status.textContent=strings.fail;}
      finally{el('validate').disabled=false;}
    };
    el('restore').onclick=async()=>{
      const boxes=[...groups.querySelectorAll(':checked')];
      const reviewed=token;
      if(!reviewed||!boxes.length)return;
      const title=boxes.map(box=>box.parentElement.textContent.trim()).join(' · ');
      if(!await ask(strings.ask+' '+title,strings.confirm,true) || token!==reviewed)return;
      const args=new URLSearchParams({token:reviewed,sections:boxes.map(box=>box.value).join(','),confirm:'restore'});
      reset();el('validate').disabled=true;
      try{
        const reply=await fetch('/api/backup/restore?'+args,{method:'POST'});
        status.textContent=reply.ok?strings.wait:await reply.text();
      }catch{status.textContent=strings.fail;}
      finally{el('validate').disabled=false;}
    };
  })();</script>)JS");
  return h;
}

void stream(WebServer& s) {
  if (!s.hasRaw()) {
    s.client().stop();
    return;
  }
  auto& raw=s.raw();
  if (raw.status==RAW_START) {
    incoming=String();
    complete=false;
    const int size=s.header("Content-Length").toInt();
    receive=webHasPassword() && webAllowed(s,GATE_MAINT) && size>0 &&
      size<=int(ConfigBackup::maxJson) && s.header("Content-Type")=="application/json" &&
      incoming.reserve(size);
    if (!receive && (size<0 || size>int(ConfigBackup::maxJson))) s.client().stop();
  } else if (raw.status==RAW_WRITE && receive) {
    receive=raw.totalSize<=ConfigBackup::maxJson &&
      incoming.concat(reinterpret_cast<const char*>(raw.buf),raw.currentSize);
    if (!receive) s.client().stop();
  } else if (raw.status==RAW_END) {
    complete=receive && incoming.length()==raw.totalSize;
    if (!complete) incoming=String();
  } else if (raw.status==RAW_ABORTED) {
    incoming=String();
    complete=false;
  }
}

void routes(WebServer& s) {
  s.on("/api/backup",HTTP_GET,[&s] {
    if (!require(s)) return;
    JsonDocument doc;
    if (!ConfigBackup::exportTo(doc)) {
      s.send(500,"text/plain; charset=utf-8",l10n("Could not export supported settings.","Nie udało się wyeksportować ustawień."));
      return;
    }
    String payload;
    const auto length=measureJsonPretty(doc);
    if (length>ConfigBackup::maxJson || !payload.reserve(length) || serializeJsonPretty(doc,payload)!=length) {
      s.send(503);
      return;
    }
    s.sendHeader("Cache-Control","no-store");
    s.sendHeader("Content-Disposition","attachment; filename=fhs-pro-config.json");
    s.send(200,"application/json",payload);
  });
  s.on("/api/backup/validate",HTTP_POST,[&s] {
    if (!require(s)) {incoming=String();return;}
    if (!complete || !s.hasRaw()) {s.send(400);return;}
    complete=false;
    proposal.clear();
    token=0;
    const bool valid=ConfigBackup::parse(proposal,incoming.c_str(),incoming.length());
    incoming=String();
    if (!valid) {
      proposal.clear();
      s.send(400,"text/plain; charset=utf-8",l10n(
        "Invalid or incomplete settings, or incompatible firmware or hardware.",
        "Nieprawidłowe lub niekompletne ustawienia albo niezgodna wersja firmware lub sprzętu."));
      return;
    }
    do {token=esp_random() & 0x7fffffffu;} while (!token);
    owner=s.client().remoteIP();
    expires=millis()+120000;
    JsonDocument answer;
    answer["token"]=token;
    for (const auto& section:sectionNames)
      if (!proposal["sections"][section.id].isNull()) answer["sections"][section.id]=l10n(section.en,section.pl);
    String text;
    serializeJson(answer,text);
    s.sendHeader("Cache-Control","no-store");
    s.send(200,"application/json",text);
  },[&s] {stream(s);});
  s.on("/api/backup/restore",HTTP_POST,[&s] {
    if (!require(s)) return;
    if (!token || int32_t(millis()-expires)>=0 || owner!=s.client().remoteIP() ||
        s.arg("token")!=String(token) || s.arg("confirm")!="restore") {
      s.send(409,"text/plain; charset=utf-8",l10n("Validate the file again.","Sprawdź plik ponownie."));
      return;
    }
    if (busy()) {
      s.send(409,"text/plain; charset=utf-8",l10n("Wait for the current operation to end.","Poczekaj na zakończenie bieżącej operacji."));
      return;
    }
    const String requested=s.arg("sections");
    if (!requested.length() || requested.length()>64) {s.send(400);return;}
    JsonDocument selected;
    selected.set(proposal);
    auto sections=selected["sections"].as<JsonObject>();
    for (const auto& section:sectionNames) {
      if ((','+requested+',').indexOf(String(",")+section.id+",")<0) sections.remove(section.id);
    }
    String canonical;
    for (JsonPair section:sections) {
      if (canonical.length()) canonical+=',';
      canonical+=section.key().c_str();
    }
    // The preview sends the section order shown on the page, which may differ
    // from the file's order. Validate exact names and reject duplicates.
    unsigned count=0;
    for (size_t i=0;i<requested.length();++i) if (requested[i]==',') ++count;
    if (canonical.length()!=requested.length() || sections.size()!=count+1 ||
        !ConfigBackup::validate(selected)) {s.send(400);return;}
    if (!ConfigBackup::destinationsSafe(selected)) {
      s.send(409,"text/plain; charset=utf-8",l10n(
        "A manager with saved credentials would change address. Deselect the Filament managers section.",
        "Zmieniłby się adres menedżera z zapisanymi danymi dostępowymi. Odznacz sekcję Menedżery filamentów."));
      return;
    }
    proposal.clear();
    token=0;
    if (!ConfigBackup::stage(selected)) {
      s.send(503,"text/plain; charset=utf-8",l10n("Could not prepare restore in NVS.","Nie udało się przygotować przywracania w NVS."));
      return;
    }
    s.send(202,"application/json","{\"pending\":true}");
    delay(350);
    ESP.restart();
  });
}
}

extern const WebPage PAGE_BACKUP={"/backup",label,GATE_MAINT,nullptr,body,routes,false};
#endif
