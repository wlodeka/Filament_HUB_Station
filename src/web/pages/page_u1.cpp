#include "web/web_pages.h"

#include <ArduinoJson.h>

#include "services/backend_job.h"
#include "services/u1_service.h"
#include "web/web_shell.h"

namespace {

const char* label() { return "Snapmaker U1"; }

const char u1Css[] PROGMEM = R"css(
<style>
.u1-page .card {min-width:0}
.u1-page [hidden] {display:none!important}
.u1-page .card h2 {margin-bottom:10px}
.u1-primary {display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px}
.u1-primary>div {background:var(--surface-2);border:1px solid var(--line-soft);border-radius:9px;padding:7px 10px}
.u1-page dt {color:var(--ink-soft);font-size:12px}
.u1-page dd {color:var(--ink);font-size:13px;font-weight:550;overflow-wrap:anywhere}
.u1-page dd[data-tone=good] {color:var(--good)}
.u1-page dd[data-tone=warn] {color:var(--warn)}
.u1-page dd[data-tone=bad] {color:var(--bad)}
.u1-details {display:flex;flex-wrap:wrap;gap:8px 20px;margin:10px 0 14px}
.u1-details dd {font-size:12px;font-weight:500}
.u1-alert,.u1-warning {background:var(--warn-bg);border-left:3px solid var(--warn-line);
  border-radius:5px;padding:8px 10px;font-size:12.5px;color:var(--ink-2)}
.u1-alert {margin-bottom:10px}
.u1-channels td,.u1-channels tbody th {border-top:1px solid var(--line-soft);padding:7px 8px 7px 0;vertical-align:top}
.u1-channels tbody th {width:1%;font-size:13px;letter-spacing:0;text-transform:none;white-space:nowrap}
.u1-channels th:last-child,.u1-channels td:last-child {padding-right:0;text-align:right;white-space:nowrap}
.u1-channel-id,.u1-spool-title {color:var(--ink);font-weight:600}
.u1-active {display:block;color:var(--accent);font-size:11px;font-weight:600}
.u1-spool-id {color:var(--accent);white-space:nowrap;margin-right:5px}
.u1-spool-title {overflow-wrap:anywhere}
.u1-spool-meta {display:flex;flex-wrap:wrap;align-items:center;gap:2px 10px;font-size:12px;color:var(--ink-soft)}
.u1-color {display:inline-flex;align-items:center;gap:4px;white-space:nowrap}
.u1-swatch {width:10px;height:10px;border:1px solid var(--line);border-radius:3px}
.u1-toolhead {display:none}
.fhs-signature .u1-channels {display:block}
.fhs-signature .u1-channels thead {position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%)}
.fhs-signature .u1-channels tbody {display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px;margin-bottom:12px}
.fhs-signature .u1-channels tr {display:grid;grid-template-rows:auto 1fr auto;min-width:0;padding:12px;
  background:var(--surface-2);border:1px solid var(--line-soft);border-radius:12px}
.fhs-signature .u1-channels tr[data-active=true] {border-color:var(--accent);background:var(--accent-dim)}
.fhs-signature .u1-channels tbody th,.fhs-signature .u1-channels td {width:auto;border:0;text-align:start;padding:0;white-space:normal}
.fhs-signature .u1-channels tbody th {min-height:44px;margin-bottom:9px}
.fhs-signature .u1-channel-id {font-size:1.04rem;line-height:1.2}
.fhs-signature .u1-toolhead {display:block;position:relative;float:left;margin:6px 11px 6px 0;width:25px;height:32px;
  background:var(--line);border:1px solid var(--ink-soft);border-radius:6px}
.fhs-signature .u1-toolhead::before {content:"";position:absolute;inset:5px;width:13px;height:13px;border-radius:50%;
  background:var(--filament,var(--quiet));border:1px solid var(--ink-soft)}
.fhs-signature .u1-toolhead::after {content:"";position:absolute;width:8px;height:4px;left:8px;top:-5px;
  background:var(--ink-soft);box-shadow:0 36px var(--ink-soft)}
.fhs-signature .u1-weight {margin-top:8px;color:var(--accent);font-weight:720;font-size:1.04rem}
@media(max-width:980px){.fhs-signature .u1-channels tbody{grid-template-columns:repeat(2,minmax(0,1fr))}}
@media(max-width:420px){.fhs-signature .u1-channels tbody{grid-template-columns:minmax(0,1fr)}}
.u1-weight {font-variant-numeric:tabular-nums}
.u1-readout {display:grid;grid-template-columns:1fr 1fr;gap:8px 16px;border-top:1px solid var(--line-soft);padding-top:10px;margin-top:4px}
.u1-settings {display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:14px 20px}
.u1-advanced {border-left:1px solid var(--line-soft);padding-left:20px}
.u1-warning {margin-top:10px}
.u1-actions {border-top:1px solid var(--line-soft);padding-top:12px;margin-top:14px}
.u1-actions .msg:empty {display:none}
.u1-page #u1-url {width:100%;font-family:var(--mono)}
.u1-page #u1-url::placeholder {color:var(--ink-3);opacity:1}
.u1-page #u1-url:-webkit-autofill {box-shadow:0 0 0 1000px var(--ground) inset;-webkit-text-fill-color:var(--ink)}
@media(max-width:600px) {
  .u1-settings,.u1-readout {grid-template-columns:1fr}
  .u1-advanced {border-left:0;border-top:1px solid var(--line-soft);padding:12px 0 0}
  .u1-page #u1-url {font-size:16px}
}
@media(max-width:390px) {
  .u1-primary {gap:5px}
  .u1-primary>div {padding:5px 6px}
  .u1-channels th {letter-spacing:.03em}
}
</style>
)css";

String body() {
  const auto& cfg = U1::settings();
  String html;
  html.reserve(10000);
  html += FPSTR(u1Css);
  html += F("<div class='grid u1-page'><section class='card wide'><h2>Status</h2>"
            "<p id='u1-alert' class='u1-alert' role='status' hidden></p>"
            "<dl class='u1-primary'>"
            "<div><dt id='u1-route'>U1</dt><dd id='u1-printer'>Checking</dd></div>");
#ifdef FILAMENT_HUB_U1
  html += F("<div><dt>Print state</dt><dd id='u1-print'>&mdash;</dd></div>"
            "<div><dt>Spoolman</dt><dd id='u1-inventory'>Checking</dd></div></dl>");
#else
  html += F("<div><dt>Spoolman</dt><dd id='u1-inventory'>Checking</dd></div>"
            "<div><dt>Print state</dt><dd id='u1-print'>&mdash;</dd></div></dl>");
#endif
  html += F("<dl class='u1-details'>"
            "<div><dt>Klippy</dt><dd id='u1-klippy'>&mdash;</dd></div>"
            "<div><dt>Requests (U1 / Spoolman)</dt><dd id='u1-codes'>&mdash;</dd></div>"
            "<div><dt>Snapshot</dt><dd id='u1-age'>&mdash;</dd></div>"
            "<div><dt>Mapping</dt><dd id='u1-mapping'>&mdash;</dd></div>"
            "<div id='u1-afc-row'><dt>AFC-Lite</dt><dd id='u1-afc'>&mdash;</dd></div>"
            "<div id='u1-rfid-row' hidden><dt id='u1-mode-status-label'>RFID</dt><dd id='u1-rfid'>&mdash;</dd></div></dl>"
            "<table class='u1-channels'><thead><tr><th scope='col'>Channel</th>"
            "<th scope='col'>Spool &amp; filament</th><th scope='col'>Remaining</th></tr></thead>"
            "<tbody id='u1-channels'></tbody></table>"
            "<dl class='u1-readout'><div><dt>NFC candidate</dt><dd id='u1-candidate'>&mdash;</dd></div>"
            "<div><dt>Assign</dt><dd id='u1-assignment' role='status'>&mdash;</dd></div></dl></section>"
            "<section class='card wide' aria-label='Snapmaker U1 configuration'>");
  if (webGateOpen(GATE_CONFIG)) {
    html += F("<section><h2>Assign by ID</h2><div class='actions'>"
              "<label>Channel <select id='id-head'><option value='0'>E0</option><option value='1'>E1</option>"
              "<option value='2'>E2</option><option value='3'>E3</option></select></label>"
              "<label>Spoolman ID <input id='id-spool' inputmode='numeric' maxlength='6' size='7'></label>"
              "<button id='id-find' type='button' class='quiet'>Search</button></div>"
              "<p id='id-preview' class='u1-spool-title' role='status'></p>"
              "<button id='id-confirm' type='button' hidden>Confirm Assign</button></section>"
              "<div class='u1-settings'><section aria-labelledby='u1-connection-heading'>"
              "<h2 id='u1-connection-heading'>Connection</h2>"
              "<div class='field'><label class='check'><span class='switch'>"
              "<input id='u1-enabled' type='checkbox'");
    if (cfg.enabled) html += F(" checked");
    html += F("><i></i></span>Enable integration</label></div>"
              "<div class='field'><label for='u1-url'>Moonraker address</label>"
              "<input id='u1-url' type='text' inputmode='url' autocomplete='off' autocapitalize='none' "
              "spellcheck='false' maxlength='95' placeholder='http://printer.local:7125' value='");
    html += htmlEsc(cfg.origin);
    html += F("'></div><div class='field'><label for='u1-mode'>Integration mode</label>"
              "<select id='u1-mode'><option value='paxx12'");
    if (!cfg.stock) html += F(" selected");
    html += F(">PAXX12</option><option value='stock'");
    if (cfg.stock) html += F(" selected");
    html += F(">STOCK</option></select></div>"
              "<div id='u1-bridge-field' class='field'><label for='u1-bridge'>Stock Bridge address</label>"
              "<input id='u1-bridge' type='text' inputmode='url' autocomplete='off' "
              "spellcheck='false' maxlength='95' placeholder='http://server.local:8095' value='");
    html += htmlEsc(cfg.bridge);
    html += F("'></div></section><section id='u1-paxx-options' class='u1-advanced' aria-labelledby='u1-experimental-heading'>"
              "<h2 id='u1-experimental-heading'>Experimental</h2>"
              "<label class='check'><span class='switch'>"
              "<input id='u1-assign' type='checkbox' aria-describedby='u1-assign-warning'");
    if (cfg.experimentalAssign) html += F(" checked");
    html += F("><i></i></span>Enable PAXX12 Assign (NFC and ID)</label>"
              "<p id='u1-assign-warning' class='u1-warning'>RFID External is required for NFC only.</p></section></div>"
              "<div class='inrow u1-actions'>"
              "<button id='u1-save' type='button'>Save</button>"
              "<button id='u1-test' class='quiet' type='button'>Test saved address</button>"
              "<span id='u1-msg' class='msg' role='status'></span></div>");
  } else {
    html += F("<h2>Connection</h2><p class='hint'>Enable Configuration in the device's Web interface settings "
              "to edit the Moonraker address or test it on demand.</p>");
  }
  html += F("</section></div>");
  html += R"html(
<script>
(() => {
  const el = id => document.getElementById(id);
  const dash = '\u2014';
  const text = (id, value) => {
    const node = el(id);
    if (node.textContent !== value) node.textContent = value;
  };
  const tr = value => window.fhsLocale ? window.fhsLocale(value) : value;
  function status(id, value, tone) {
    text(id, value);
    el(id).dataset.tone = tone;
  }
  function linkTone(value) {
    if (value === 'Online') return 'good';
    if (value === 'Offline') return 'bad';
    return '';
  }
  function add(parent, tag, className, value) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (value) node.textContent = value;
    parent.append(node);
    return node;
  }
  function drawChannels(channels) {
    const table = el('u1-channels');
    table.replaceChildren();
    for (const ch of channels) {
      const row = table.insertRow();
      row.dataset.active = ch.active ? 'true' : 'false';
      const channel = add(row, 'th');
      channel.scope = 'row';
      const toolhead = add(channel,'span','u1-toolhead');
      toolhead.setAttribute('aria-hidden','true');
      if (/^[0-9a-f]{6}$/i.test(ch.color)) toolhead.style.setProperty('--filament','#'+ch.color);
      add(channel, 'span', 'u1-channel-id', ch.channel);
      add(channel, 'div', 'hint', ch.tools || dash);
      if (ch.active) add(channel, 'span', 'u1-active', 'Active');

      const spool = row.insertCell();
      const title = add(spool, 'div', 'u1-spool-title');
      const id = ch.spool_id > 0 ? '#' + ch.spool_id : (ch.spool_id === 0 ? 'Unassigned' : dash);
      add(title, 'span', 'u1-spool-id', id);
      if (ch.name) title.append(document.createTextNode(ch.name));
      const meta = add(spool, 'div', 'u1-spool-meta');
      add(meta, 'span', '', (ch.vendor || dash) + ' · ' + (ch.material || dash));
      if (ch.color) {
        const color = add(meta, 'span', 'u1-color');
        if (/^[0-9a-f]{6}$/i.test(ch.color)) {
          const swatch = add(color, 'span', 'u1-swatch');
          swatch.style.backgroundColor = '#' + ch.color;
          swatch.setAttribute('aria-hidden', 'true');
        }
        color.append(document.createTextNode('#' + ch.color));
      }
      if (ch.archived) add(meta, 'span', '', 'Archived');
      if (ch.metadata_stale) add(meta, 'span', '', 'Stale');
      const weight = row.insertCell();
      weight.className = 'u1-weight';
      weight.textContent = ch.grams == null ? dash : Math.round(ch.grams) + ' g';
    }
  }
  let revision = 0;
  async function refresh() {
    const request = ++revision;
    try {
      const response = await fetch('/api/u1/status', {cache:'no-store'});
      if (!response.ok) throw new Error(response.status);
      const v = await response.json();
      if (request !== revision) return;
      text('u1-route', tr(v.stock ? 'U1 via Stock Bridge' : 'U1 direct'));
      status('u1-printer', v.printer, linkTone(v.printer));
      status('u1-inventory', v.inventory, linkTone(v.inventory));
      status('u1-print', v.state || dash, v.has_data && v.stale ? 'warn' : '');
      text('u1-klippy', v.klippy || dash);
      text('u1-codes', v.printer_code + ' / ' + v.inventory_code);
      status('u1-age', v.has_data ? tr('%u s ago').replace('%u', v.age_s) + (v.stale ? ' ' + tr('(stale)') : '') : dash,
        v.has_data && v.stale ? 'warn' : '');
      status('u1-mapping', v.stock ? 'Stock Bridge' :
        (v.has_data ? (v.mapping_complete ? 'Complete' : 'Incomplete or ambiguous') : dash),
        !v.stock && v.has_data && !v.mapping_complete ? 'warn' : '');
      el('u1-afc-row').hidden = v.stock;
      if (el('u1-mode') && !configDirty) {
        el('u1-mode').value = v.stock ? 'stock' : 'paxx12';
        el('u1-bridge').value = v.bridge;
        el('u1-url').value = v.origin;
        el('u1-enabled').checked = v.enabled;
        el('u1-assign').checked = v.experimental_assign;
        showMode();
      }
      status('u1-afc', v.has_data ? (v.afc_agrees ? 'Agrees' : 'Unavailable or mismatch') : dash,
        v.has_data && !v.afc_agrees ? 'warn' : '');
      el('u1-rfid-row').hidden = !v.stock && !v.experimental_assign;
      text('u1-mode-status-label', v.stock ? 'Stock Bridge' : 'RFID');
      text('u1-rfid', v.rfid_external_status || dash);
      drawChannels(v.channels);
      text('u1-candidate', v.candidate_id ?
        '#' + v.candidate_id + ' ' + v.candidate_name : 'No current NFC candidate');
      text('u1-assignment', v.assign_status || ((v.stock && v.enabled) || v.experimental_assign ?
        'Enabled' : 'Off'));
      el('u1-alert').hidden = true;
    } catch (error) {
      if (request !== revision) return;
      text('u1-alert', 'GUITION status unavailable. Displayed data may be stale.');
      el('u1-alert').hidden = false;
    }
  }
  async function action(button, path, body) {
    const savedEdits = edits;
    button.disabled = true;
    try {
      const response = await fetch(path, {method:'POST', headers:{'Content-Type':'application/json'},
        body: JSON.stringify(body)});
      if (!response.ok) throw new Error(await response.text());
      text('u1-msg', path.endsWith('/test') ? 'Test queued. See Status.' : 'Settings saved.');
      if (path.endsWith('/config') && edits === savedEdits) configDirty = false;
      await refresh();
    } catch (error) {
      text('u1-msg', error.message || 'Request failed');
    } finally {
      button.disabled = false;
    }
  }
  let configDirty = false, edits = 0;
  const find = el('id-find'), confirmId = el('id-confirm');
  let preview, previewRevision = 0;
  function resetPreview() {
    ++previewRevision;
    preview = null;
    if (confirmId) {
      confirmId.hidden = true;
      text('id-preview', '');
    }
  }
  async function assignId(confirm) {
    const channel = Number(el('id-head').value), raw = el('id-spool').value.trim();
    const body = {channel, spool_id:Number(raw)};
    if (confirm) {
      if (!preview || preview.channel !== channel || preview.spool_id !== body.spool_id) return resetPreview();
      body.ticket = preview.ticket;
    }
    resetPreview();
    const current = previewRevision;
    if (configDirty) return text('id-preview', tr('Save settings first.'));
    if (!/^[1-9]\d{0,5}$/.test(raw)) return text('id-preview', tr('Enter Spoolman ID'));
    find.disabled = true;
    try {
      const r = await fetch('/api/u1/assign-id', {method:'POST',
        headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
      if (!r.ok) throw new Error(await r.text());
      const v = await r.json();
      if (current !== previewRevision) return;
      if (confirm) {
        text('id-preview', tr('See Assign status above.'));
        await refresh();
      } else {
        preview = {...body, ticket:v.ticket};
        text('id-preview', ['E'+channel, '#'+raw, v.vendor, v.material, v.name,
          v.color && '#'+v.color].filter(Boolean).join(' · '));
        confirmId.hidden = false;
      }
    } catch (error) {
      if (current === previewRevision) text('id-preview', tr(error.message || 'Request failed'));
    } finally { find.disabled = false; }
  }
  if (find) {
    resetPreview();
    find.onclick = () => assignId(false);
    confirmId.onclick = () => assignId(true);
    for (const id of ['id-head','id-spool']) el(id).addEventListener('input', resetPreview);
  }
  function showMode() {
    if (!el('u1-mode')) return;
    const stock = el('u1-mode').value === 'stock';
    el('u1-bridge-field').hidden = !stock;
    el('u1-url').closest('.field').hidden = stock;
    el('u1-paxx-options').hidden = stock;
  }
  for (const id of ['u1-mode','u1-bridge','u1-url','u1-enabled','u1-assign'])
    el(id)?.addEventListener('input', () => { ++edits; resetPreview(); configDirty = true; showMode(); });
  showMode();
  const save = el('u1-save');
  const test = el('u1-test');
  if (save) save.onclick = () => action(save, '/api/u1/config', {
    enabled:el('u1-enabled').checked, origin:el('u1-url').value.trim(),
    experimental_assign:el('u1-assign').checked, stock:el('u1-mode').value === 'stock',
    bridge:el('u1-bridge').value.trim()
  });
  if (test) test.onclick = () => action(test, '/api/u1/test', {});
  async function poll() {
    await refresh();
    setTimeout(poll, 1000);
  }
  poll();
})();
</script>
)html";
  return html;
}

void sendStatus(WebServer& srv) {
  const auto& state = U1::snapshot();
  const uint32_t now = millis();
  const bool stale = U1::stale(now);
  JsonDocument doc;
  doc["enabled"] = U1::settings().enabled;
  doc["stock"] = U1::settings().stock;
  if (webGateOpen(GATE_CONFIG)) {
    doc["bridge"] = U1::settings().bridge;
    doc["origin"] = U1::settings().origin;
  }
  doc["experimental_assign"] = U1::settings().experimentalAssign;
  doc["assigning"] = U1::assigning();
  doc["rfid_external_status"] = U1::externalRfidStatus();
  char assignText[96];
  U1::assignStatus(assignText, U1::settings().stock);
  doc["assign_status"] = assignText;
  doc["has_data"] = state.hasData;
  doc["stale"] = stale;
  doc["age_s"] = state.hasData ? (now - state.updatedAt) / 1000 : 0;
  doc["state"] = state.state;
  doc["klippy"] = state.klippy;
  doc["printer"] = U1::linkText(stale && state.printer == U1::Link::Online ? U1::Link::Offline : state.printer);
  doc["inventory"] = U1::linkText(state.inventory);
  doc["printer_code"] = state.printerCode;
  doc["inventory_code"] = state.inventoryCode;
  doc["worker_stack_free"] = state.workerStackFree;
  const auto memory = backendJobMemory();
  auto memoryJson = doc["backend_memory"].to<JsonObject>();
  memoryJson["internal_free"] = memory.internalFree;
  memoryJson["internal_largest"] = memory.internalLargest;
  memoryJson["psram_free"] = memory.psramFree;
  memoryJson["psram_largest"] = memory.psramLargest;
  memoryJson["wait"] = backendJobWaitText(backendJobWaitReason());
  doc["mapping_complete"] = state.mappingComplete;
  doc["afc_agrees"] = state.afcAgrees;
  auto mapping = doc["logical_to_physical"].to<JsonArray>();
  for (const int e : state.mapping) mapping.add(e);
  auto channels = doc["channels"].to<JsonArray>();
  for (int e = 0; e < U1::channelCount; ++e) {
    const auto& ch = state.channel[e];
    auto entry = channels.add<JsonObject>();
    entry["channel"] = String("E") + e;
    entry["assign_ready"] = U1::assignAllowed(e);
    char tools[12];
    U1::formatTools(ch.logicalMask, tools);
    entry["tools"] = String(tools);
    entry["spool_id"] = ch.spoolId;
    entry["afc_spool_id"] = ch.afcId;
    entry["active"] = !stale && state.active == e;
    entry["color"] = ch.color;
    entry["name"] = ch.name;
    entry["vendor"] = ch.vendor;
    entry["material"] = ch.material;
    entry["archived"] = ch.archived;
    entry["metadata_stale"] = ch.metadata &&
        (state.inventory != U1::Link::Online || now - ch.metadataAt > 60000);
    if (ch.hasWeight) entry["grams"] = ch.grams;
  }
  const auto spool = U1::candidate();
  doc["candidate_id"] = spool.spoolId;
  doc["candidate_name"] = spool.name;
  String json;
  serializeJson(doc, json);
  srv.sendHeader("Cache-Control", "no-store");
  srv.send(200, "application/json", json);
}

void routes(WebServer& srv) {
  srv.on("/api/u1/status", HTTP_GET, [&srv]() {
    if (webRequire(srv, GATE_OPEN, label())) sendStatus(srv);
  });
  srv.on("/api/u1/assign-id", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_CONFIG, label())) return;
    JsonDocument doc;
    const String body = srv.arg("plain");
    if (body.length() > 160 || deserializeJson(doc, body) ||
        !doc["channel"].is<int>() || !doc["spool_id"].is<int>()) {
      srv.send(400, "text/plain", "Enter Spoolman ID");
      return;
    }
    const int channel = doc["channel"], id = doc["spool_id"];
    srv.sendHeader("Cache-Control", "no-store");
    if (!doc["ticket"].isUnbound()) {
      if (doc["ticket"].is<uint32_t>() && U1::confirmById(channel, id, true, doc["ticket"]))
        srv.send(202, "application/json", "{}");
      else srv.send(409, "text/plain", "Check ID, U1 and Assign settings");
      return;
    }
    U1::Channel spool;
    uint32_t ticket;
    const int code = U1::previewById(channel, id, true, spool, ticket);
    if (code != 200) {
      srv.send(code == 404 ? 404 : 409, "text/plain", "Check ID, U1 and Assign settings");
      return;
    }
    doc["ticket"] = ticket;
    doc["name"] = spool.name;
    doc["vendor"] = spool.vendor;
    doc["material"] = spool.material;
    doc["color"] = spool.color;
    String json;
    serializeJson(doc, json);
    srv.send(200, "application/json", json);
  });
  srv.on("/api/u1/config", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_CONFIG, label())) return;
    JsonDocument doc;
    const String payload = srv.arg("plain");
    if (payload.length() > 384 || deserializeJson(doc, payload) ||
        !doc["enabled"].is<bool>() || !doc["origin"].is<const char*>() ||
        (!doc["experimental_assign"].isUnbound() && !doc["experimental_assign"].is<bool>())) {
      srv.send(400, "text/plain", "Invalid U1 settings.");
      return;
    }
    const bool enabled = doc["enabled"].as<bool>();
    if ((!doc["stock"].isUnbound() && !doc["stock"].is<bool>()) ||
        (!doc["bridge"].isUnbound() && !doc["bridge"].is<const char*>())) {
      srv.send(400, "text/plain", "Invalid U1 settings.");
      return;
    }
    const bool stock = doc["stock"] | U1::settings().stock;
    const char* bridge = doc["bridge"] | static_cast<const char*>(U1::settings().bridge);
    char normalizedBridge[U1::originSize]{};
    if ((*bridge && !U1::normalizeOrigin(bridge, normalizedBridge)) || (stock && !*normalizedBridge)) {
      srv.send(400, "text/plain", "Invalid Stock Bridge address.");
      return;
    }
    const char* raw = doc["origin"].as<const char*>();
    char origin[U1::originSize]{};
    if ((*raw && !U1::normalizeOrigin(raw, origin)) || (enabled && !stock && !*origin)) {
      srv.send(400, "text/plain", "Enter a Moonraker address as http://host[:port].");
      return;
    }
    if (U1::assigning()) {
      srv.send(409, "text/plain", "Wait for the current assignment to finish.");
      return;
    }
    const bool experimentalAssign = doc["experimental_assign"] | U1::settings().experimentalAssign;
    if (!U1::saveIntegration(enabled, origin, experimentalAssign, stock, normalizedBridge)) {
      srv.send(500, "text/plain", "Could not save U1 settings.");
      return;
    }
    srv.send(200, "application/json", "{\"ok\":true}");
  });
  srv.on("/api/u1/test", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_CONFIG, label())) return;
    if (!U1::testConnection()) {
      srv.send(409, "text/plain", "Save the Moonraker address and connect to Wi-Fi first.");
      return;
    }
    srv.send(202, "application/json", "{\"queued\":true}");
  });
}

} // namespace

extern const WebPage PAGE_U1;
const WebPage PAGE_U1 = {"/u1", label, GATE_OPEN, nullptr, body, routes, false};
