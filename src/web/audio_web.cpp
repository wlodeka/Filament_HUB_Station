#ifdef FHS_AUDIO_GUITION
#include "audio_web.h"

#include <Arduino.h>
#include <WebServer.h>
#include "edition_text.h"
#include "ui/audio_settings.h"
#include "web/web_access.h"
#include "web/web_shell.h"
#include "lang.h"

void appendAudioSettings(String& html) {
  const auto config = Audio::settings();
  html += F("<section class='card'><h2>");
  html += editionText("Sound");
  html += F("</h2><form id='fhs-audio'>");
  for (const auto& option : audioToggles) {
    html += F("<label class='check'><span class='switch'><input type='checkbox' name='");
    html += option.key;
    html += "'";
    if (config.*option.value) html += F(" checked");
    html += F("><i></i></span>");
    html += editionText(option.label);
    html += F("</label>");
  }
  html += F("<div class='field'><label for='fhs-audio-volume'>");
  html += editionText("Volume");
  html += F("</label><div class='inrow'><input id='fhs-audio-volume' name='volume' "
            "type='range' min='0' max='100' value='");
  html += String(config.volume);
  html += F("'><output for='fhs-audio-volume'></output></div></div>"
            "<div class='inrow'><button type='submit'>");
  html += T(STR_W_SAVE);
  html += F("</button><button type='button' class='quiet'>");
  html += editionText("Test sound");
  html += F("</button></div><p class='hint'>");
  html += editionText("The test uses saved settings.");
  html += F("</p><p class='msg' role='status'></p></form></section>"
            "<script>(()=>{const f=document.getElementById('fhs-audio'),v=f.elements.volume,"
            "out=f.querySelector('output'),msg=f.querySelector('[role=status]'),"
            "test=f.querySelector('button[type=button]'),save=f.querySelector('button[type=submit]');"
            "const update=()=>out.textContent=v.value+'%';v.addEventListener('input',update);update();"
            "async function send(path, body){save.disabled=test.disabled=true;try{"
            "const r=await fetch(path,{method:'POST',body});msg.textContent=await r.text();"
            "msg.classList.toggle('bad',!r.ok);}catch{msg.classList.add('bad');msg.textContent=");
  html += jsStr(editionText("Sound request failed."));
  html += F(";}finally{save.disabled=test.disabled=false;}}"
            "f.addEventListener('submit',e=>{e.preventDefault();const data=new URLSearchParams();"
            "for(const input of f.querySelectorAll('input')) "
            "data.set(input.name,input.type==='checkbox'?(input.checked?'1':'0'):input.value);"
            "send('/api/audio',data);});test.onclick=()=>send('/api/audio/test');})();</script>");
}

void audioWebRoutes(WebServer& server) {
  server.on("/api/audio", HTTP_POST, [&server]() {
    if (!webRequire(server, GATE_CONFIG, editionText("Sound"))) return;
    const auto invalid = [&server]() {
      server.send(400, "text/plain; charset=utf-8", editionText("Invalid sound settings."));
    };
    Audio::Settings config;
    for (const auto& option : audioToggles) {
      const String value = server.arg(option.key);
      if (value != "0" && value != "1") { invalid(); return; }
      config.*option.value = value == "1";
    }
    const String volume = server.arg("volume");
    if (volume.isEmpty() || volume.length() > 3) { invalid(); return; }
    for (unsigned i = 0; i < volume.length(); ++i) {
      if (volume[i] < '0' || volume[i] > '9') { invalid(); return; }
    }
    const long level = volume.toInt();
    if (level > 100) { invalid(); return; }
    config.volume = level;
    const bool ok = Audio::save(config);
    server.send(ok ? 200 : 500, "text/plain; charset=utf-8",
                editionText(ok ? "Sound settings saved." : "Could not save sound settings."));
  });
  server.on("/api/audio/test", HTTP_POST, [&server]() {
    if (!webRequire(server, GATE_CONFIG, editionText("Sound"))) return;
    const auto config = Audio::settings();
    if (!config.enabled || !config.volume) {
      server.send(409, "text/plain; charset=utf-8", editionText("Enable sound and turn it up."));
      return;
    }
    const bool ok = Audio::play(Audio::Event::Test);
    server.send(ok ? 200 : 503, "text/plain; charset=utf-8",
                editionText(ok ? "Sound queued." : "Sound unavailable."));
  });
}
#endif
