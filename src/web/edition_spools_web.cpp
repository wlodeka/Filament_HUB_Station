#ifdef FILAMENT_HUB_U1
#include "edition_spools_web.h"
#include "services/edition_spools.h"
#include "web/web_access.h"
#include "web/web_pages.h"
#include "edition_text.h"
#include "web/color_web.h"

const __FlashStringHelper* editionSpoolForm() {
  return FPSTR(R"html(
<section class='card wide'><h2>New spool</h2>
<form id='fhs-create' class='fields'>
<div class='field'><label>Filament source <select id='fhs-mode'><option value='new'>New filament</option><option value='existing'>Existing filament</option></select></label></div>
<fieldset id='fhs-existing' hidden disabled>
<div class='field'><label>Filament <select name='filament_id' id='fhs-filament' required><option value=''>Choose filament</option></select></label></div>
<div class='inrow'><button type='button' id='fhs-prev'>Prev</button><button type='button' id='fhs-next'>Next</button><span id='fhs-page'></span></div>
</fieldset>
<fieldset class='grid' id='fhs-new'>
<div class='field'><label>Manufacturer <input type='text' name='vendor' list='fhs-vendors' maxlength='64' required></label>
<datalist id='fhs-vendors'></datalist><button type='button' id='fhs-load-vendors'>Load existing manufacturers</button></div>
<div class='field'><label>Filament name <input type='text' name='name' maxlength='64' required></label></div>
<div class='field'><label>Material <input type='text' name='material' value='PLA' maxlength='32' required></label></div>
<div class='field'><label>Color <input type='color' name='color' value='#808080'></label></div>
<div class='field'><label>Diameter (mm) <input type='number' name='diameter' min='0.5' max='5' step='0.01' value='1.75' required></label></div>
<div class='field'><label>Density (g/cm³) <input type='number' name='density' min='0.1' max='10' step='0.01' value='1.24' required></label></div>
<div class='field'><label>Nozzle (°C, optional) <input type='number' name='nozzle' min='0' max='500'></label></div>
<div class='field'><label>Bed (°C, optional) <input type='number' name='bed' min='0' max='200'></label></div>
</fieldset><div class='grid'>
<div class='field'><label>Nominal filament weight (g) <input type='number' name='weight' value='1000' min='1' max='30000' required></label></div>
<div class='field'><label>Empty spool (g) <input type='number' name='tare' min='0' max='30000' step='0.1' required></label></div>
</div>
<fieldset id='fhs-pad'><legend>Spool on the scale</legend>
<p id='fhs-pad-status' class='hint' role='status'></p>
<div class='rows'>
<div class='row'><span>Current NFC UID</span><code id='fhs-pad-uid'></code></div>
<div class='row'><span>Tag type</span><span id='fhs-pad-type'></span></div>
<div class='row'><span>Gross weight</span><span id='fhs-pad-gross'></span></div>
<div class='row'><span>Empty spool weight</span><span id='fhs-pad-tare'></span></div>
<div class='row'><span>Remaining filament weight</span><span id='fhs-pad-net'></span></div>
</div>
<label class='check'><input id='fhs-pad-link' type='checkbox'> <span>Link current NFC tag</span></label>
<label class='check'><input id='fhs-pad-measure' type='checkbox'> <span>Save measured filament weight</span></label>
<button id='fhs-pad-confirm' type='button' class='quiet' hidden>Confirm current NFC tag</button>
</fieldset>
<button class='block' type='submit'>Create spool</button>
<button type='button' class='quiet' id='fhs-retry' hidden>Check or finish registration</button>
<p id='fhs-create-result' class='msg' role='status'></p>
</form></section>
<style>
#fhs-create fieldset{border:0;min-width:0;padding:0;margin:0}
#fhs-create fieldset[hidden]{display:none}
#fhs-create .field label{display:flex;flex-direction:column;gap:5px}
#fhs-create .field label :is(input,select){flex:none;max-width:100%}
#fhs-create .grid{grid-template-columns:repeat(2,minmax(0,1fr));align-items:end}
#fhs-create .grid .field{min-width:0}
#fhs-create .grid .field label :is(input,select){width:100%;box-sizing:border-box}
@media(max-width:520px){#fhs-create .grid{grid-template-columns:minmax(0,1fr)}}
</style>
<script>
(() => {
const form = document.getElementById('fhs-create');
const status = document.getElementById('fhs-create-result');
const button = form.querySelector('[type=submit]');
const storageKey = 'fhs-pending-create';
const byId = id => document.getElementById('fhs-' + id);
const tr = text => window.fhsLocale ? window.fhsLocale(text) : text;
const pad = byId('pad');
const retry = pad && byId('retry');
const link = pad && byId('pad-link');
const measure = pad && byId('pad-measure');
const confirm = pad && byId('pad-confirm');
let live = null, selected = null, requiresConfirm = false, consumed = '', measureTouched = false;
const pending = () => JSON.parse(sessionStorage.getItem(storageKey) || 'null');
const samePlacement = () => selected && live && live.uid === selected.uid && live.placement === selected.placement;
const grams = value => Number.isFinite(value) ? Number(value.toFixed(1)) + ' g' : '—';
function paintPad() {
  const level = Number(form.elements.tare.value);
  const empty = form.elements.tare.value !== '' && Number.isFinite(level) && level >= 0 ? level : NaN;
  const old = pending();
  byId('pad-uid').textContent = live?.uid || '—';
  byId('pad-type').textContent = live?.kind || '—';
  byId('pad-gross').textContent = grams(live?.gross);
  byId('pad-tare').textContent = grams(empty);
  byId('pad-net').textContent = live?.stable && live.gross >= empty ? grams(live.gross - empty) : '—';
  byId('pad-status').textContent = tr(requiresConfirm ? 'Tag changed or was removed. Confirm the current tag.' :
    !live?.uid ? 'No current NFC tag' : !live.unknown ? 'Tag known or lookup in progress' :
    live.stable ? 'Stable measurement' : live.calibrated ? 'Waiting for a stable measurement' : 'Calibrated measurement unavailable');
  const restartUid = old ? JSON.parse(old.body).uid : '';
  confirm.hidden = !live?.uid || (restartUid ? live.uid !== restartUid :
    (!requiresConfirm || !live.unknown));
  retry.hidden = !old;
  measure.disabled = !link.checked || !live?.stable || !samePlacement();
  if (!measure.disabled && !measureTouched) measure.checked = true;
  link.disabled = !link.checked && !live?.unknown;
  button.textContent = tr(link.checked ? 'Create spool & link NFC' : 'Create spool');
}
function selectLive() {
  selected = live;
  requiresConfirm = false;
  link.checked = true;
  measureTouched = false;
  measure.checked = live.stable;
  paintPad();
}
async function pollPad() {
  if (button.disabled || pollingPad) return;
  pollingPad = true;
  try {
    const response = await fetch('/api/edition/spool/pad', {cache:'no-store'});
    if (!response.ok) throw Error();
    live = await response.json();
  } catch { live = null; }
  finally { pollingPad = false; }
  if (selected && !samePlacement()) requiresConfirm = true;
  if (!selected && !requiresConfirm && !pending() && live?.unknown && live.uid !== consumed) selectLive();
  if (live?.uid && live.uid !== consumed) consumed = '';
  paintPad();
}
let pollingPad = false;
if (pad) {
  confirm.onclick = () => {
    const old = pending();
    if (live?.uid && (!old || JSON.parse(old.body).uid === live.uid)) selectLive();
  };
  measure.onchange = () => { measureTouched = true; };
  link.onchange = () => {
    if (link.checked && live?.unknown) selectLive();
    else { if (!link.checked) { measure.checked = false; consumed = live?.uid || ''; selected = null; requiresConfirm = false; } paintPad(); }
  };
  form.elements.tare.addEventListener('input', paintPad);
  setInterval(pollPad, 750);
  pollPad();
}
async function submitSpool(resume = false) {
  if (button.disabled) return;
  const previous = pending();
  if (resume && !previous) return;
  const payload = resume ? JSON.parse(previous.body) : Object.fromEntries(new FormData(form));
  for (const field of ['diameter', 'density', 'weight', 'tare', 'filament_id', 'nozzle', 'bed']) {
    if (payload[field] === '' || payload[field] === undefined) delete payload[field];
    else payload[field] = Number(payload[field]);
  }
  if (payload.color?.startsWith('#')) payload.color = payload.color.slice(1);
  if (pad && !resume && link.checked) {
    if (!samePlacement() || requiresConfirm || !live.unknown) {
      status.textContent = tr('Confirm the current NFC tag before saving.');
      return;
    }
    payload.uid = selected.uid;
    payload.measured = measure.checked;
    if (measure.checked) {
      if (!live.stable || !Number.isFinite(live.gross) || live.gross < payload.tare ||
          live.gross - payload.tare > payload.weight) {
        status.textContent = tr('Check the calibration, tare and measured weight.');
        return;
      }
      payload.gross = live.gross;
    }
  }
  const body = JSON.stringify(payload);
  if (previous && previous.body !== body) {
    status.textContent = tr('A create operation is unresolved. Restore its original values to check the result.');
    return;
  }
  payload.key = previous ? previous.key : [...crypto.getRandomValues(new Uint8Array(12))].map(n => n.toString(16).padStart(2,'0')).join('');
  if (payload.uid) {
    payload.placement = samePlacement() && !requiresConfirm && payload.uid === live.uid ?
      live.placement : previous?.placement;
  }
  sessionStorage.setItem(storageKey, JSON.stringify({body, key:payload.key, placement:payload.placement}));
  button.disabled = true;
  status.textContent = tr('Creating spool...');
  try {
    const start = await fetch('/api/edition/spool', {method:'POST', headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)});
    if (!start.ok) {
      if (!previous) sessionStorage.removeItem(storageKey);
      throw new Error(await start.text());
    }
    const {job} = await start.json();
    for (let i = 0; i < 80; ++i) {
      await new Promise(resolve => setTimeout(resolve, 750));
      const response = await fetch('/api/edition/spool?job=' + job, {cache:'no-store'});
      if (response.status === 202) continue;
      if (!response.ok) throw new Error('Check Spoolman before retrying.');
      const result = await response.json();
      status.textContent = (result.spool_id ? tr('Spool #%d saved.').replace('%d', result.spool_id) + ' ' : '') +
        (result.ok ? '' : tr(result.message || 'Check Spoolman before retrying.')) +
        (result.linked ? ' ' + tr('NFC link verified.') : '') +
        (result.weighed ? ' ' + tr('Measured filament weight verified.') : '') +
        (!result.ok && result.filament_id ? ' ' + tr('Filament #%d.').replace('%d', result.filament_id) : '') +
        (!result.ok && result.vendor_id ? ' ' + tr('Manufacturer #%d.').replace('%d', result.vendor_id) : '');
      if (!result.unconfirmed) sessionStorage.removeItem(storageKey);
      if (pad && result.ok) {
        consumed = payload.uid || live?.uid || '';
        selected = null;
        requiresConfirm = false;
        link.checked = measure.checked = false;
        if (form.elements.name) form.elements.name.value = '';
      }
      return;
    }
    throw new Error('Result unavailable. Check Spoolman before retrying.');
  } catch (err) {
    status.textContent = tr(err instanceof TypeError ?
      'Result unavailable. Check Spoolman before retrying.' : err.message);
  }
  finally { button.disabled = false; if (pad) paintPad(); }
}
form.addEventListener('submit', event => { event.preventDefault(); return submitSpool(); });
if (retry) retry.onclick = () => submitSpool(true);
const mode = byId('mode');
const filament = byId('filament');
let page = 0, more = false, loading = false;
async function lookup(kind, offset = 0) {
  if (loading || button.disabled) return;
  loading = button.disabled = true;
  try {
    const start = await fetch('/api/edition/spool/options?kind=' + kind + '&offset=' + offset, {cache:'no-store'});
    if (!start.ok) throw Error('Spoolman busy or offline. Try again.');
    const {job} = await start.json();
    for (let i = 0; i < 20; ++i) {
      await new Promise(resolve => setTimeout(resolve, 500));
      const response = await fetch('/api/edition/spool?job=' + job, {cache:'no-store'});
      if (response.status === 202) continue;
      const result = await response.json();
      if (!result.ok) throw Error(result.message);
      if (kind === 'vendors') {
        byId('vendors').replaceChildren(...result.vendors.map(name => new Option(name, name)));
      } else {
        filament.replaceChildren(new Option('Choose filament', ''), ...result.filaments.map(row => {
          const item = new Option([row.vendor?.name, row.name, '#' + row.id].filter(Boolean).join(' · '), row.id);
          item.dataset.weight = row.weight || 1000;
          item.dataset.tare = row.spool_weight ?? '';
          return item;
        }));
        page = offset / 6; more = result.more;
        byId('page').textContent = 'Page ' + (page + 1);
      }
      status.textContent = '';
      return;
    }
    throw Error('List unavailable. Try again.');
  } catch (err) {
    status.textContent = tr(err instanceof TypeError ? 'List unavailable. Try again.' : err.message);
  }
  finally { loading = button.disabled = false; }
}
mode.onchange = () => {
  const existing = mode.value === 'existing';
  byId('existing').hidden = byId('existing').disabled = !existing;
  byId('new').hidden = byId('new').disabled = existing;
  if (existing) lookup('filaments');
};
byId('load-vendors').onclick = () => lookup('vendors');
byId('prev').onclick = () => lookup('filaments', Math.max(0, page - 1) * 6);
byId('next').onclick = () => lookup('filaments', (page + Number(more)) * 6);
filament.onchange = () => {
  if (!filament.value) return;
  const item = filament.selectedOptions[0];
  form.elements.weight.value = item.dataset.weight;
  form.elements.tare.value = item.dataset.tare;
  if (pad) paintPad();
};
})();
</script>
)html");
}

extern const WebPage PAGE_EDITION_SPOOL = {
  "/new-spool", []() { return "New spool"; }, GATE_MAINT, nullptr,
  []() -> String {
    String h = editionSpoolForm();
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
    h += colorWizardWeb();
#endif
    return h;
  }, nullptr
};

void editionSpoolWebRoutes(WebServer& server) {
  server.on("/api/edition/spool/pad", HTTP_GET, [&server]() {
    if (!webRequire(server, GATE_MAINT, "Filaments & NFC")) return;
    const auto pad = editionSpoolPad();
    JsonDocument json;
    json["uid"] = pad.uid;
    json["placement"] = pad.placement;
    json["unknown"] = pad.unknown;
    json["calibrated"] = pad.calibrated;
    json["stable"] = pad.stable;
    if (pad.calibrated) json["gross"] = pad.gross;
    if (pad.uid[0]) json["kind"] = strlen(pad.uid) == 11 ? "MIFARE Classic" : "NTAG";
    String body;
    serializeJson(json, body);
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", body);
  });
  server.on("/api/edition/spool/options", HTTP_GET, [&server]() {
    if (!webRequire(server, GATE_MAINT, "Filaments & NFC")) return;
    EditionSpoolRequest request;
    const String kind = server.arg("kind");
    if (kind != "vendors" && kind != "filaments") { server.send(400); return; }
    request.action = kind == "vendors" ? EditionSpoolAction::Vendors : EditionSpoolAction::List;
    const auto offset = server.arg("offset").toInt();
    if (offset < 0 || offset > 600000 || offset % 6) { server.send(400); return; }
    request.offset = offset;
    const uint32_t id = editionStartSpoolJob(request);
    server.sendHeader("Cache-Control", "no-store");
    if (!id) { server.send(409, "text/plain", "Spoolman busy or offline."); return; }
    server.send(202, "application/json", String("{\"job\":") + id + "}");
  });
  server.on("/api/edition/spool", HTTP_POST, [&server]() {
    if (!webRequire(server, GATE_MAINT, "Filaments & NFC")) return;
    JsonDocument json;
    EditionSpoolRequest request;
    if (server.arg("plain").length() > 768 || deserializeJson(json, server.arg("plain")) ||
        !editionReadSpoolRequest(json.as<JsonObjectConst>(), request)) {
      server.send(400, "text/plain", "Check the required fields and values.");
      return;
    }
    const uint32_t id = editionStartSpoolJob(request);
    if (!id) { server.send(409, "text/plain", "Spoolman busy or offline."); return; }
    server.send(202, "application/json", String("{\"job\":") + id + "}");
  });
  server.on("/api/edition/spool", HTTP_GET, [&server]() {
    if (!webRequire(server, GATE_MAINT, "Filaments & NFC")) return;
    server.sendHeader("Cache-Control", "no-store");
    const char* result = editionSpoolResult(strtoul(server.arg("job").c_str(), nullptr, 10));
    if (result) server.send(200, "application/json", result);
    else server.send(202, "application/json", "{}");
  });
}
#endif
