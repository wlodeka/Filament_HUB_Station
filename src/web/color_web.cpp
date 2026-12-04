#include "color_web.h"
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <ArduinoJson.h>
#include "hardware/as7341.h"
#include "esp_system.h"
#include "app_config.h"
#include "app/app_state.h"
#include "services/breadcrumb.h"
#include "services/optical_color.h"
#include "services/edition_spools.h"
#include "web/spectrum_web.h"
#include "web/web_pages.h"
#include "web/web_server.h"
#include "edition_text.h"

namespace {
bool present() { return Spectrum::reading().present || Spectrum::reading().ledUnconfirmed; }
const char* title() { return editionText("Color Analyzer"); }
String panel(bool wizard) {
  String h;
  if (wizard) {
    h += F("<div id='color-entry' class='inrow'><span id='color-field-swatch'></span><code id='color-field-hex'></code>"
           "<button type='button' id='color-field-edit'>Edit Color</button>");
    if(Spectrum::reading().present) h += F("<button type='button' id='color-open'>Measure color</button>");
    h += F("</div><dialog id='color-dialog' class='card'>");
  }
  h += wizard ? F("<section id='color-tool' class='card wide'><h2>Filament color measurement</h2>") :
                F("<section id='color-tool' class='card wide'><h2>Color Analyzer</h2>");
  h += F("<div id='color-measure-view'>"
         "<div class='color-layout'><div class='color-result'><div id='color-swatch' aria-hidden='true'></div>"
         "<div><strong id='color-hex'>—</strong> <span id='color-rgb'></span></div><p id='color-kind'></p>"
         "<div class='inrow'><button type='button' id='color-measure'>Measure color</button>"
         "<button type='button' id='color-edit' disabled>Edit Color</button>");
  if (wizard) h += F("<button type='button' id='color-use' disabled>Use color</button><button type='button' id='color-close'>Cancel</button>");
  else h += F("<button type='button' id='color-copy' disabled>Copy HEX</button><button type='button' id='color-cal'>Calibrate optics</button>");
  h += F("</div><div class='color-status'><span id='color-sensor'></span><span id='color-cal-state'></span></div>"
         "<p id='color-status' role='status'></p></div>");
  if(!wizard) h += F("<div class='color-spectrum'><h3>AS7341 channel readings</h3><p>The strongest of F1–F8 fills its bar; the others are shown relative to it.</p>"
                    "<div id='color-chart' aria-label='Spectral channels'></div></div>");
  h += F("</div></div>");
  h += wizard ? F("<section id='color-editor' hidden>") : F("<dialog id='color-editor' class='card'>");
  h += F("<h2>Edit Color</h2><div id='color-editor-swatch' class='color-preview'></div>"
         "<label>HEX <input id='color-editor-hex' type='text' maxlength='7' spellcheck='false'></label>"
         "<div id='color-editor-channels'></div>"
         "<div class='inrow'><button type='button' id='color-editor-use'>Use color</button>"
         "<button type='button' id='color-editor-cancel'>Cancel</button></div>");
  h += wizard ? F("</section>") : F("</dialog>");
  if (!wizard) {
    h += F("<section id='color-existing'><button id='color-review' type='button' disabled>Assign color</button>"
           "<p id='color-existing-message' role='status'>Measure color first.</p></section>"
           "<dialog id='color-targets' class='card' aria-labelledby='color-target-title'>"
           "<h2 id='color-target-title'>Assign color</h2>"
           "<div id='color-modes'><div class='inrow'>"
           "<button id='color-nfc' type='button'>Recognized NFC spool</button>"
           "<button id='color-stock' type='button'>Choose spool from inventory</button>"
           "</div><p id='color-nfc-info'></p></div>"
           "<div id='color-inventory' hidden>"
           "<form id='color-search'><label for='color-query'>Filament name or spool ID</label>"
           "<input id='color-query' type='search' maxlength='64' placeholder='E.g. 22 or PETG'>"
           "<button>Search</button></form>"
           "<div id='color-stock-rows'></div><div id='color-stock-pages'>"
           "<button id='color-prev' type='button'>Prev</button><button id='color-next' type='button'>Next</button></div></div>"
           "<section id='color-proposal' hidden><h3 id='color-existing-summary'></h3>"
           "<div class='color-comparison'><div><strong>Current color</strong>"
           "<div id='color-old-swatch' class='color-preview'></div><code id='color-old-hex'></code></div>"
           "<div><strong>New color</strong><div id='color-new-swatch' class='color-preview'></div>"
           "<code id='color-new-hex'></code></div></div>"
           "<p id='color-linked'></p><p id='color-shared-warning'></p>"
           "<button id='color-update' type='button'>Confirm filament color update</button></section>"
           "<p id='color-target-note' role='status'></p><div id='color-target-actions' class='inrow'>"
           "<button id='color-target-back' type='button' hidden>Back</button>"
           "<button id='color-target-cancel' type='button'>Cancel</button></div></dialog>");
    h += F("<div id='color-guide' hidden><p id='color-instruction'></p><div class='inrow'>"
           "<button type='button' id='color-capture'>Capture reference</button>"
           "<button type='button' id='color-cancel'>Cancel</button></div></div>"
           "<details id='color-profile-section'><summary>Optical parameters</summary><p>Changing measurement settings requires a new optical calibration.</p>"
           "<form id='color-profile' class='fields grid'><label>Gain <select name='gain'><option value='0'>0.5×</option>");
    for (int i=1;i<=10;++i) h += "<option value='" + String(i) + "'>" + String(1 << (i-1)) + "×</option>";
    h += F("</select></label><label>Integration per pass (ms) <input name='ms' type='number' min='5' max='100' required></label>"
           "<label>LED current (mA) <input name='current' type='number' min='4' max='10' step='2' required></label>"
           "<button>Save optical settings</button><button class='danger' id='color-reset' type='button'>Reset optical settings</button></form></details>"
           "<details id='color-correction-section'><summary>Color Correction</summary>"
           "<div class='color-correction-layout'><div class='color-live-preview'>"
           "<div class='color-comparison'>"
           "<div><div id='color-before' class='color-preview'></div><span>After Optical Calibration</span><code id='color-before-hex'></code></div>"
           "<div><div id='color-after' class='color-preview'></div><span>After Color Correction</span><code id='color-after-hex'></code></div>"
           "</div><p id='color-preview-note' role='status' hidden>Unsaved correction preview</p></div>"
           "<form id='color-correction' class='fields'><div class='color-sliders'>"
           "<label><input name='enabled' type='checkbox' checked> Enable color correction</label>"
           "<label>Saturation (%) <output id='color-sat-value'></output><input name='saturation' type='range' min='100' max='220' step='5' value='200'></label>"
           "<label>Red hue correction (°) <output id='color-hue-value'></output><input name='hue' type='range' min='-30' max='0' step='1' value='-30'></label>"
           "<label>Brightness (%) <output id='color-bright-value'></output><input name='brightness' type='range' min='80' max='130' step='5' value='100'></label>"
           "</div><details id='color-advanced'><summary>Advanced color correction"
           " <span id='color-advanced-active' hidden>Advanced profile active</span></summary>"
           "<div class='color-sliders'><label><input name='detail' type='checkbox'> Enable detail correction</label>");
    const struct { const char* key; const char* label; int min,max,step,value; } sliders[]={
      {"extra","Extra saturation (%)",100,180,5,135},{"red","Detail red hue (°)",-15,20,1,7},
      {"orange","Orange hue (°)",-15,30,1,10},{"yellow","Yellow brightness (%)",80,120,1,95},
      {"blue","Blue brightness (%)",80,130,1,107},{"green","Green brightness (%)",80,130,1,90},
    };
    for (const auto& slider:sliders) {
      h += String("<label><span>")+slider.label+"</span> <output id='color-"+slider.key+"-value'></output><input name='"+
           slider.key+"' type='range' min='"+slider.min+"' max='"+slider.max+"' step='"+slider.step+"' value='"+slider.value+"'></label>";
    }
    h += F("</div></details><div class='inrow color-actions'><button id='color-correction-save' disabled>Save color correction</button>"
           "<button id='color-correction-default' type='button'>Restore correction defaults</button>"
           "<button id='color-correction-cancel' type='button'>Cancel</button></div>"
           "<p id='color-correction-status' role='status'></p></form></div></details>"
           "<details id='color-diagnostics'><summary>Raw AS7341 diagnostics</summary>"
           "<div class='color-layout color-diagnostic-grid'>"
           "<section><h3>Active optical settings</h3><dl id='color-diag-active'></dl></section>"
           "<section><h3>Last measurement settings</h3><p id='color-diag-empty'>No measurement yet</p>"
           "<dl id='color-diag-last'></dl></section></div>"
           "<section class='color-diagnostic-channels' id='color-diag-channel-section' hidden>"
           "<h3>Spectral channels</h3><dl id='color-diag-channels'></dl></section>"
           "<p id='color-reset-info' class='color-reset-info'></p>"
           "<div class='inrow color-actions'><button id='color-snapshot' type='button' disabled>Copy measurement snapshot</button>"
           "<span id='color-snapshot-status' role='status'></span></div>"
           "<label id='color-snapshot-field' hidden>Measurement snapshot"
           "<textarea id='color-snapshot-text' rows='12' readonly></textarea></label></details>");
  }
  h += F("</section>");
  if (wizard) h += F("</dialog>");
  h += FPSTR(R"color(
<style>
#color-dialog,#color-tool dialog{position:fixed;inset:0;margin:auto;color:inherit;background:var(--surface,#222);width:min(490px,calc(100vw - 24px));max-width:calc(100vw - 24px);max-height:calc(100dvh - 24px);overflow:auto;overscroll-behavior:contain}
#color-dialog,#color-tool dialog{height:fit-content}
#color-dialog{padding:0}
#color-dialog:not([open]),#color-tool dialog:not([open]){display:none}
#color-dialog::backdrop,#color-tool dialog::backdrop{background:rgb(0 0 0 / 72%)}
html:has(#color-dialog[open],#color-tool dialog[open]){overflow:hidden}
#color-dialog #color-tool{margin:0;border:0}
#color-tool{width:min(100%,960px);margin-inline:auto}
.color-layout{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,285px),1fr));gap:12px}
@media(min-width:740px){#color-tool:not(#color-dialog #color-tool) .color-layout{grid-template-columns:minmax(0,1fr) minmax(0,1fr)}}
.color-result,.color-spectrum,#color-existing{min-width:0;background:var(--surface-2);border:1px solid var(--line-soft);border-radius:12px;padding:12px}
#color-tool details,#color-tool #color-existing{margin-top:12px}
#color-swatch{height:clamp(72px,17vh,155px);border:1px solid var(--line-soft);border-radius:10px;margin-bottom:8px}
.color-preview{height:clamp(72px,13vh,130px);border:1px solid var(--line-soft);border-radius:8px}
.color-correction-layout{display:grid;grid-template-areas:"preview" "controls";align-items:start;gap:14px;margin-top:8px}
.color-live-preview{grid-area:preview;min-width:0}
#color-correction{grid-area:controls;min-width:0}
.color-comparison,.color-sliders{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px}
.color-sliders>label:first-child{grid-column:1/-1}
.color-comparison>div,.color-diagnostic-grid>section,.color-diagnostic-channels{min-width:0;background:var(--surface-2);border:1px solid var(--line-soft);border-radius:10px;padding:10px}
.color-comparison span,.color-comparison code{display:block}
.color-comparison span{min-height:2.6em;margin-top:8px;font-size:.88rem;line-height:1.3}
.color-comparison code{font-size:clamp(.95rem,2.4vw,1.3rem);font-weight:700;font-variant-numeric:tabular-nums}
#color-advanced-active{display:inline-block;margin-inline-start:.35em;color:var(--accent);font-size:.8rem}
#color-preview-note{margin:8px 0 0;color:var(--warn,#e9a43c)}
#color-tool .color-actions{display:flex;flex-wrap:wrap;gap:8px;margin-block:12px}
.color-diagnostic-grid,.color-diagnostic-channels{margin-top:12px}
.color-diagnostic-grid h3,.color-diagnostic-channels h3{margin:0 0 8px}
#color-diagnostics dl{margin:0;font-variant-numeric:tabular-nums}
.color-diagnostic-grid dl{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:5px 12px}
#color-diagnostics dd{margin:0;text-align:end}
.color-diagnostic-channels dl{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,96px),1fr));gap:7px}
.color-diagnostic-channels dl div{display:flex;justify-content:space-between;gap:4px;padding:5px;border:1px solid var(--line-soft);border-radius:5px}
.color-reset-info{overflow-wrap:anywhere}
#color-snapshot-text{display:block;width:100%;margin-top:6px;resize:vertical;font-family:monospace}
@media(min-width:860px){
  .color-correction-layout{grid-template-areas:"controls preview";grid-template-columns:minmax(0,1.15fr) minmax(0,1fr)}
  .color-live-preview{position:sticky;top:8px}
}
@media(max-width:520px){
  .color-sliders{grid-template-columns:minmax(0,1fr)}
  .color-live-preview{position:sticky;top:0;z-index:1;background:var(--surface);padding-bottom:8px}
  .color-live-preview .color-preview{height:64px}
}
#color-entry{display:flex;flex-wrap:wrap;align-items:center;gap:7px}
#color-field-swatch{display:inline-block;width:38px;height:30px;border:1px solid var(--line-soft);border-radius:5px}
#color-entry button{width:auto}
#color-tool [hidden]{display:none}
#color-editor label{display:block;margin:10px 0}
#color-editor-channels label{display:grid;grid-template-columns:1.5rem minmax(0,1fr) 4rem;gap:8px;align-items:center}
#color-editor-channels input[type=number]{width:100%;padding-inline:4px}
.color-status{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}
.color-status span{border:1px solid var(--line-soft);border-radius:14px;padding:2px 8px;font-size:.82rem}
.color-status span[data-ok='true']{color:var(--accent)}
.color-status span[data-ok='false']{color:var(--warn,#e9a43c)}
#color-hex{font-size:1.55rem;font-family:monospace}
#color-chart label{display:grid;grid-template-columns:max-content minmax(0,1fr) 3.2rem;white-space:nowrap;gap:7px;align-items:center;margin:8px 0;font-variant-numeric:tabular-nums}
#color-chart label>span:last-child{text-align:right}
#color-chart .channel-track{height:9px;border-radius:5px;background:var(--ground);overflow:hidden}
#color-chart .channel-fill{display:block;height:100%;border-radius:5px}
#color-tool .inrow{flex-wrap:wrap}
#color-tool input[type=range]{width:100%}
#color-measure:not(:disabled){background:var(--accent);border-color:var(--accent);color:var(--ground);font-weight:750}
#color-editor-hex{width:min(100%,11rem);margin-inline-start:.5rem;font-family:monospace;font-size:1.05rem}
#color-targets{max-width:min(calc(100% - 24px),38rem);max-height:calc(100% - 24px);box-sizing:border-box;overflow:auto}
#color-targets [hidden]{display:none}
#color-targets:has(#color-inventory:not([hidden])){width:650px;max-width:calc(100% - 24px);padding:clamp(12px,3vw,24px)}
#color-search{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:8px 12px;margin-top:16px}
#color-search label{grid-column:1/-1;color:var(--ink-2)}
#color-search input{width:100%;min-width:0;min-height:44px;box-sizing:border-box;padding:10px 12px;
  background:var(--surface-2);color:var(--ink);border:1px solid var(--line);border-radius:8px;font-size:16px}
#color-search input::placeholder{color:var(--ink-2);opacity:1}
#color-search :is(input,button):focus-visible,#color-stock-rows button:focus-visible{
  outline:2px solid var(--accent);outline-offset:2px}
#color-search button,#color-stock-pages button{min-height:44px}
#color-stock-rows{display:grid;gap:10px;margin-block:16px}
#color-stock-rows button{display:grid;grid-template-columns:auto minmax(0,1fr);align-items:center;
  gap:12px;width:100%;min-height:66px;padding:10px 12px;text-align:left;overflow-wrap:anywhere;white-space:normal}
.color-inventory-chip{width:36px;height:36px;border:1px solid var(--line-soft);border-radius:7px}
.color-inventory-info{display:grid;gap:4px}
.color-inventory-meta{display:flex;flex-wrap:wrap;gap:2px 6px;color:var(--ink-2);font-size:.84rem;font-weight:400}
.color-inventory-meta code{font-size:inherit;white-space:nowrap}
#color-stock-pages{display:flex;justify-content:space-between;gap:12px}
#color-targets:has(#color-inventory:not([hidden])) #color-target-actions{
  justify-content:flex-end;margin-top:16px;padding-top:14px;border-top:1px solid var(--line-soft)}
#color-targets:has(#color-inventory:not([hidden])) #color-target-actions button{min-height:44px}
@media(max-width:450px){
  #color-search{column-gap:8px}
  #color-search input,#color-stock-rows button{padding-inline:9px}
  #color-stock-rows button{gap:9px}
  .color-inventory-chip{width:30px;height:30px}
}
#color-shared-warning{color:var(--warn)}
#color-targets .color-preview{margin-block:5px;height:clamp(35px,8vh,64px)}
@media(max-width:450px){#color-proposal strong{display:block;min-height:2.85em}}
</style>
<script>
(() => {
  const $ = id => document.getElementById('color-' + id);
  const tr = text => window.fhsLocale ? window.fhsLocale(text) : text;
  const dialog = $('dialog'), profile = $('profile'), correction = $('correction');
  const editor = $('editor'), chartRoot = $('chart');
  const route = '/api/optics';
  let token = 0, job = 0, sending = false, polling = null, current = '', seen = null, reloadProfile = false;
  let opticsEdited = false;
  let savedCorrection = null, savedDetail = null, draftRevision = null, submittedRevision = null;
  let previewGeneration = 0, renderedDiagnostics = '';
  let draft = false, proposal = null, currentSpool = null, originalPlacement = null;
  const targets=$('targets');
  let assignmentState=null, inventoryRequest=null, offset=0, filter='', hasMore=false, inventoryOpen=false, inventoryMessage='';
  let editingField=false, palette='', wizardField;
  const details = ['extra','red','orange','yellow','blue','green'];
  const identity = place => place ? String(place.placement) + '/' + (place.uid || '') : '';
  const targetIdentity = place => place?.spool ? [identity(place),place.spool,place.filament].join('/') : '';
  const adjustment = () => {
    const {saturation,hue,enabled,brightness} = correction.elements;
    const values={saturation:saturation.value,hue:hue.value,brightness:brightness?.value || 100,enabled:enabled.checked ? 1 : 0};
    if(correction.elements.detail) {
      values.detail=correction.elements.detail.checked?1:0;
      for(const field of details) values[field]=correction.elements[field].value;
    }
    return values;
  };
  const captions = () => {
    if (!correction) return;
    const a=adjustment();
    for (const [id,value] of [['sat-value',a.saturation],['hue-value',a.hue],['bright-value',a.brightness]])
      if ($(id)) $(id).textContent=value;
    for (const field of details) if ($(field+'-value')) $(field+'-value').textContent=a[field];
  };
  function useSavedCorrection() {
    if (!correction || !savedCorrection) return;
    const {saturation,hue,enabled,brightness} = correction.elements;
    saturation.value=savedCorrection.saturation;
    hue.value=savedCorrection.hue;
    enabled.checked=savedCorrection.enabled;
    if(brightness) brightness.value=savedCorrection.brightness;
    if(correction.elements.detail && savedDetail) {
      correction.elements.detail.checked=savedDetail.enabled;
      for (const field of details) correction.elements[field].value=savedDetail[field];
    }
    draft=false;
    draftRevision=savedCorrection.revision;
    captions();
    $('correction-status').textContent=tr(savedCorrection.status);
  }
  const preview = (before,after) => {
    if (!correction) return;
    for (const [side,hex] of [['before',before],['after',after]]) {
      $(side).style.background = hex ? '#'+hex : '';
      $(side+'-hex').textContent = hex ? '#'+hex : '—';
    }
  };
  function refreshPreview() {
    ++previewGeneration;
    refresh();
  }
  function diagnosticFacts(list, facts, grouped = false) {
    list.replaceChildren();
    for (const [label,value] of facts) {
      const key=document.createElement('dt'), data=document.createElement('dd');
      key.textContent=tr(label);
      data.textContent=value;
      if (grouped) {
        const row=document.createElement('div');
        row.append(key,data);
        list.append(row);
      } else list.append(key,data);
    }
  }
  function renderDiagnostics(active, last) {
    if (!active) return;
    const data=JSON.stringify([active,last]);
    if (renderedDiagnostics===data) return;
    renderedDiagnostics=data;
    const optics = p => [
      ['Gain', p.gainMultiplier+'×'], ['Integration per pass (ms)', p.integrationMsPerPass],
      ['LED current (mA)', p.ledCurrentMa], ['Measurement light', tr(p.ledEnabled?'On':'Off')],
      ['Samples used for the median', p.medianSamples],
    ];
    diagnosticFacts($('diag-active'), optics(active));
    $('diag-empty').hidden=!!last;
    $('diag-channel-section').hidden=!last;
    diagnosticFacts($('diag-last'), last ? [
      ...optics(last.as7341), ['Measurement duration', (last.durationMs/1000).toLocaleString(document.documentElement?.lang||undefined,{maximumFractionDigits:3})+' s'],
      ['Measurement status', tr(last.status)],
    ] : []);
    diagnosticFacts($('diag-channels'), last ? Object.entries(last.channels) : [], true);
  }
  const show = (hex, manual = false) => {
    current = hex;
    $('hex').textContent = hex || '—';
    $('swatch').style.background = hex;
    $('rgb').textContent = hex ? 'RGB ' + [1,3,5].map(i=>parseInt(hex.slice(i,i+2),16)).join(' / ') : '';
    if ($('kind')) $('kind').textContent = hex ? tr(manual ? 'Manually adjusted color' : 'Measured color') : '';
    if ($('copy')) $('copy').disabled = !hex;
    $('edit').disabled = !hex;
    if ($('use')) $('use').disabled = !hex;
    if (targets) paintAssignment();
    if (hex && !editor) $('edit').value = hex;
  };
  const hexValid = text => /^#[0-9A-F]{6}$/i.test(text);
  const sliders=[], numbers=[];
  function drawEdit(value) {
    palette=value;
    $('editor-swatch').style.background=value;
    $('editor-hex').value=value;
    $('editor-use').disabled=false;
    sliders.forEach((s,i)=>s.value=numbers[i].value=parseInt(value.slice(1+i*2,3+i*2),16));
  }
  function showEditor(value) {
    if(!hexValid(value)) return;
    drawEdit(value);
    if(dialog) { $('measure-view').hidden=true; editor.hidden=false; }
    else editor.showModal();
  }
  function hideEditor() {
    if(dialog) {
      editor.hidden=true; $('measure-view').hidden=false;
      if(editingField) dialog.close();
    } else editor.close();
    editingField=false;
  }
  function paintField() {
    if(!wizardField || !$('field-swatch')) return;
    $('field-swatch').style.background=wizardField.value;
    $('field-hex').textContent=wizardField.value.toUpperCase();
  }
  if(editor) {
    const swatches=['#E94A53','#33C882','#479DF4'];
    for (const [i,channel] of ['R','G','B'].entries()) {
      const row=document.createElement('label');
      const slider=document.createElement('input'), number=document.createElement('input');
      slider.type='range'; number.type='number';
      for(const field of [slider,number]) {field.min=0;field.max=255;field.step=1;field.setAttribute('aria-label',channel);}
      slider.style.accentColor=swatches[i];
      row.append(channel,slider,number);
      $('editor-channels').append(row);
      sliders.push(slider); numbers.push(number);
      const update = field => {
        if(!/^\d{1,3}$/.test(field.value) || +field.value>255) {palette='';$('editor-use').disabled=true;return;}
        slider.value=number.value=+field.value;
        if(numbers.some(n=>!/^\d{1,3}$/.test(n.value)||+n.value>255)) return;
        drawEdit('#'+numbers.map(n=>(+n.value).toString(16).padStart(2,'0')).join('').toUpperCase());
      };
      slider.oninput=()=>update(slider);
      number.oninput=()=>update(number);
    }
    $('editor-hex').oninput=()=>{
      const value=$('editor-hex').value.toUpperCase();
      const withHash=value.startsWith('#')?value:'#'+value;
      if(hexValid(withHash)) drawEdit(withHash);
      else {palette='';$('editor-use').disabled=true;}
    };
    $('editor-use').onclick=()=>{
      if(!hexValid(palette)) return;
      if(editingField) {
        wizardField.value=palette;
        wizardField.dispatchEvent(new Event('input',{bubbles:true}));
      } else if(current) {
        proposal=null;
        if (job) {
          const body=new URLSearchParams({action:'note-manual-color',job,hex:palette.slice(1)});
          fetch(route,{method:'POST',body,keepalive:true}).catch(()=>{});
        }
        show(palette,true);
      }
      hideEditor();
    };
    $('editor-cancel').onclick=hideEditor;
  }
  const words = ['Empty the chamber and close it.', 'Insert white reference filament and close the chamber.',
                 'Insert black reference filament and close the chamber.'];
  const cancelMeasurement = id => {
    if (!id) return;
    const body=new URLSearchParams({action:'cancel-measure',job:id});
    fetch(route,{method:'POST',body}).catch(()=>{});
  };
  async function send(action, values = {}) {
    if (sending) return;
    sending = true;
    try {
      const body = new URLSearchParams({action, ...values});
      const response = await fetch(route, {method:'POST', body});
      if (!response.ok) throw Error();
      const data = await response.json();
      if (action === 'measure' && dialog && !dialog.open) { cancelMeasurement(data.id); return; }
      if (action.startsWith('correction')) {
        submittedRevision = draftRevision;
        return;
      }
      if (action === 'begin') { token = data.id; job = 0; show(''); chartRoot?.replaceChildren(); }
      else if (action === 'discard') token = 0;
      else {
        job = data.id; seen = null; proposal = null; show(''); chartRoot?.replaceChildren();
        reloadProfile = action === 'profile' || action === 'reset';
      }
    } catch {
      const target = action.startsWith('correction') ? $('correction-status') : $('status');
      target.textContent = tr('Optical operation unavailable');
    }
    finally { sending = false; }
  }
  $('measure').onclick = () => send('measure');
  if(editor) $('edit').onclick = () => showEditor(current);
  else $('edit').oninput = () => { proposal=null; show($('edit').value.toUpperCase(),true); };
  if($('copy')) $('copy').onclick = async () => {
    try { await navigator.clipboard.writeText(current); }
    catch {
      const field = document.createElement('textarea');
      field.value = current;
      $('tool').append(field); field.select();
      const ok = document.execCommand('copy'); field.remove();
      $('status').textContent = tr(ok ? 'HEX copied' : 'Copy the displayed HEX manually');
    }
  };
  if($('snapshot')) $('snapshot').onclick = async () => {
    const status = $('snapshot-status');
    const field = $('snapshot-text');
    try {
      const response = await fetch(route+'?snapshot=1',{cache:'no-store'});
      if (!response.ok) throw Error();
      const data = await response.json();
      field.value=JSON.stringify(data,null,2);
      $('snapshot-field').hidden=false;
      try {
        await navigator.clipboard.writeText(field.value);
        status.textContent=tr('Measurement snapshot copied');
      } catch {
        field.focus(); field.select();
        let copied=false;
        try {copied=document.execCommand('copy');} catch {}
        status.textContent=tr(copied ? 'Measurement snapshot copied' : 'Copy the snapshot from the text field');
      }
    } catch {
      $('snapshot-field').hidden=true;
      status.textContent=tr('Measurement snapshot unavailable');
    }
  };
  if (dialog) {
    const form = document.getElementById('fhs-create');
    const input = wizardField = form.elements.color;
    input.closest('.field').append($('entry'));
    if($('field-edit')) {
      input.hidden=true;
      input.addEventListener('input',paintField);
      paintField();
      $('field-edit').onclick=()=>{editingField=true;dialog.showModal();showEditor(input.value);};
    }
    if($('open')) $('open').onclick = () => {
      editingField=false;
      if(editor) {editor.hidden=true;$('measure-view').hidden=false;}
      job = 0; seen = null; originalPlacement=null; show(''); chartRoot?.replaceChildren(); $('status').textContent = '';
      dialog.showModal();
      refresh();
    };
    $('close').onclick = () => dialog.close();
    dialog.addEventListener('close', () => {
      cancelMeasurement(job);
      job=0; editingField=false; show('');
    });
    dialog.addEventListener('cancel', event => {
      if(editor && !editor.hidden && !editingField) {event.preventDefault(); hideEditor();}
    });
    $('use').onclick = async () => {
      if (!/^#[0-9A-F]{6}$/.test(current) || input.disabled ||
          (originalPlacement !== null && identity(currentSpool)!==originalPlacement)) return;
      const selected=current;
      if (originalPlacement !== null) {
        try {
          const response=await fetch(route,{cache:'no-store'});
          if (!response.ok || identity((await response.json()).placement)!==originalPlacement || !dialog.open) {
            show(''); return;
          }
        } catch {show(''); return;}
      }
      if (selected !== current || !dialog.open) return;
      input.value = selected;
      input.dispatchEvent(new Event('input',{bubbles:true}));
      dialog.close();
    };
  } else {
    $('cal').onclick = () => send('begin');
    $('capture').onclick = () => send('capture', {token});
    $('cancel').onclick = () => send('discard', {token});
    $('reset').onclick = () => {
      if (window.confirm(tr('Reset optical settings and references?'))) send('reset');
    };
    profile.onsubmit = event => {
      event.preventDefault();
      if (window.confirm(tr('Changing measurement settings requires a new optical calibration.')))
        send('profile', Object.fromEntries(new FormData(profile)));
    };
    profile.oninput = () => {opticsEdited=true;};
    if ($('profile-section')) $('profile-section').ontoggle = () => {
      if (!$('profile-section').open) opticsEdited=false;
      refresh();
    };
    correction.onsubmit = event => {
      event.preventDefault();
      if (draft && submittedRevision === null && draftRevision === savedCorrection?.revision)
        send('correction',{...adjustment(),revision:draftRevision});
    };
    correction.oninput = () => {draft=true; captions(); refreshPreview();};
    $('correction-default').onclick = () => {
      correction.reset();
      correction.oninput();
    };
    if ($('correction-cancel')) $('correction-cancel').onclick = () => {useSavedCorrection(); refreshPreview();};
    if ($('correction-section')) $('correction-section').ontoggle = () => {
      if (!$('correction-section').open && submittedRevision === null) useSavedCorrection();
      refreshPreview();
    };
    if ($('diagnostics')) $('diagnostics').ontoggle = () => refresh();
    $('review').onclick = () => {
      if (assignmentBlock()) return;
      inventoryMessage='';
      proposal=null;
      inventoryOpen=false;
      $('target-note').textContent='';
      paintAssignment();
      targets.showModal();
    };
    $('nfc').onclick = () => {
      if (currentSpool?.spool) inventory('inspect-color',{mode:'nfc',...currentSpool});
    };
    $('stock').onclick = () => {
      $('query').value='';
      offset=0; filter='';
      loadInventory();
    };
    $('search').onsubmit = event => {
      event.preventDefault();
      offset=0; filter=$('query').value.trim();
      loadInventory();
    };
    $('prev').onclick = () => {if (offset>=4) {offset-=4; loadInventory();}};
    $('next').onclick = () => {if (hasMore) {offset+=4; loadInventory();}};
    $('update').onclick = () => {
      if (proposal) inventory('update-color',proposal.target);
    };
    $('target-back').onclick = () => {
      if (!proposal) inventoryOpen=false;
      proposal=null;
      $('target-note').textContent='';
      paintAssignment();
    };
    $('target-cancel').onclick = () => targets.close();
    targets.addEventListener('cancel',event=>{
      if (inventoryRequest?.writing) event.preventDefault();
    });
    targets.addEventListener('close',()=>{
      inventoryRequest?.controller.abort();
      proposal=null;
      refresh();
    });
  }
  function chart(values) {
    if(!chartRoot) return;
    const ceiling=Math.max(1,...values);
    const labels = [415,445,480,515,555,590,630,680];
    const colors = ['#9E6AFF','#656DFF','#409FEA','#28C88A','#8CC943','#F2BB3B','#FE7352','#E14457'];
    $('chart').replaceChildren();
    labels.forEach((nm,i) => {
      const row = document.createElement('label');
      const meter = document.createElement('span');
      const counts = document.createElement('span');
      const fill = document.createElement('span');
      meter.className='channel-track'; fill.className='channel-fill';
      fill.style.width=Math.max(0,Math.min(100,100*values[i]/Math.max(1,ceiling)))+'%';
      fill.style.background=colors[i];
      meter.append(fill);
      counts.textContent = values[i];
      row.append('F'+(i+1)+' · '+nm+' nm',meter,counts);
      $('chart').append(row);
    });
  }
  function assignmentBlock() {
    if (!current) return 'Measure color first.';
    if (assignmentState && !assignmentState.inventoryAllowed) return 'Service access required.';
    if (assignmentState?.inventoryBlock) return assignmentState.inventoryBlock;
    if (!assignmentState || assignmentState.busy || sending) return 'Optical operation unavailable';
    return '';
  }
  function paintAssignment() {
    const block=assignmentBlock(), busy=!!inventoryRequest;
    $('review').disabled=!!block || busy;
    $('existing-message').textContent=tr(block || inventoryMessage);
    if (proposal && (proposal.selected!==current || proposal.measurement!==job ||
        proposal.revision!==savedCorrection?.revision ||
        (proposal.target.mode==='nfc' && targetIdentity(proposal.target)!==targetIdentity(currentSpool)))) {
      proposal=null;
      $('target-note').textContent=tr('Could not verify the spool or filament. Review again.');
    }
    $('nfc').disabled=!!block || busy || !currentSpool?.spool;
    $('stock').disabled=!!block || busy;
    $('nfc-info').textContent=currentSpool?.spool ?
      ['#'+currentSpool.spool,currentSpool.vendor,currentSpool.material,currentSpool.name].filter(Boolean).join(' · ') :
      tr(currentSpool?.uid ? 'Waiting for spool identification.' : 'No current NFC tag');
    $('modes').hidden=!!proposal || inventoryOpen;
    $('inventory').hidden=!!proposal || !inventoryOpen;
    $('proposal').hidden=!proposal;
    $('target-back').hidden=!proposal && !inventoryOpen;
    $('target-back').disabled=busy;
    $('target-cancel').disabled=!!inventoryRequest?.writing;
    $('update').disabled=!!block || busy || !proposal;
    $('prev').disabled=busy || !offset || !!proposal;
    $('next').disabled=busy || !hasMore || !!proposal;
    $('search').querySelector('button').disabled=busy || !!proposal;
    for (const row of $('stock-rows').querySelectorAll('button')) row.disabled=!!block || busy || !!proposal;
  }
  async function loadInventory() {
    inventoryOpen=true;
    hasMore=false;
    $('stock-rows').replaceChildren();
    const byId=/^\d+$/.test(filter);
    await inventory('list-color-spools',{offset,spool:byId?filter:0,name:byId?'':filter});
  }
  function renderInventory(reply) {
    hasMore=!!reply.more;
    for (const row of reply.spools || []) {
      const option=document.createElement('button');
      option.type='button';
      const chip=document.createElement('span'), hex=document.createElement('code');
      const info=document.createElement('span'), title=document.createElement('strong');
      const meta=document.createElement('span'), details=document.createElement('span');
      chip.className='color-inventory-chip';
      info.className='color-inventory-info';
      meta.className='color-inventory-meta';
      const color=hexValid('#'+row.color)?'#'+row.color:'';
      if (color) chip.style.backgroundColor=color;
      title.textContent=['#'+row.id,row.name].filter(Boolean).join(' · ');
      details.textContent=[row.vendor,row.material].filter(Boolean).join(' · ');
      hex.textContent=color || '—';
      meta.append(details,hex);
      info.append(title,meta);
      option.append(chip,info);
      option.onclick=()=>inventory('inspect-color',{mode:'inventory',spool:row.id});
      $('stock-rows').append(option);
    }
    return (reply.spools || []).length ? '' : 'No matching spools.';
  }
  function renderProposal(reply, target, selected, measurement, revision) {
    if (reply.spool!==+target.spool || '#'+reply.next!==selected) return false;
    proposal={token:reply.token,target,selected,measurement,revision};
    $('existing-summary').textContent=['#'+reply.spool,reply.name,reply.vendor,reply.material].filter(Boolean).join(' · ');
    for (const [which,color] of [['old',reply.old],['new',reply.next]]) {
      const value=hexValid('#'+color)?'#'+color:'';
      $(which+'-swatch').style.backgroundColor=value;
      $(which+'-hex').textContent=value || '—';
    }
    $('linked').textContent=tr('Linked spools')+' · '+reply.count;
    $('shared-warning').textContent=tr(reply.count>1 ?
      'This changes the color for all linked spools, including archived spools.' : 'Confirm the new color for this filament.');
    return true;
  }
  async function inventory(action, target) {
    if (!targets.open || inventoryRequest || assignmentBlock()) return;
    const writing=action==='update-color', listing=action==='list-color-spools';
    if (writing && !proposal) return;
    const selected=current, measurement=job, revision=savedCorrection?.revision;
    const controller=new AbortController(), signal=controller.signal;
    const request={controller,writing};
    inventoryRequest=request;
    const deadline=setTimeout(()=>controller.abort(),30000);
    $('target-note').textContent=tr('Checking Spoolman…');
    paintAssignment();
    try {
      const body = new URLSearchParams({action,...target,job:measurement,
        token:writing?proposal.token:0,hex:selected.slice(1)});
      const start = await fetch(route,{method:'POST',body,signal});
      if (!start.ok) {
        const detail=await start.text();
        throw Error(start.status===401 || start.status===403 ? 'Service access required.' :
          start.status===409 && detail ? detail : 'Could not verify the spool or filament. Review again.');
      }
      const {id} = await start.json();
      let reply;
      while (!signal.aborted) {
        await new Promise(resolve=>setTimeout(resolve,350));
        const response=await fetch('/api/edition/spool?job='+id,{cache:'no-store',signal});
        if (response.status===202) continue;
        if (!response.ok) throw Error();
        reply=await response.json(); break;
      }
      if (!reply || !targets.open || signal.aborted) throw Error();
      let note=reply.message || '';
      if (writing) {
        proposal=null;
        if (reply.ok) {
          inventoryMessage=note;
          targets.close();
        }
      } else if (reply.ok && listing) note=renderInventory(reply);
      else if (reply.ok && !renderProposal(reply,target,selected,measurement,revision)) {
        note='Could not verify the spool or filament. Review again.';
      }
      $('target-note').textContent=tr(note);
    } catch (error) {
      proposal=null;
      if (targets.open) $('target-note').textContent=tr(error.message && error.name==='Error' ? error.message :
        writing ? 'Color update could not be verified. Check Spoolman.' : 'Spoolman unavailable.');
    } finally {
      clearTimeout(deadline);
      inventoryRequest=null;
      paintAssignment();
      if (targets.open) refresh();
    }
  }
  async function refresh() {
    if (document.hidden || (dialog && (!dialog.open || editingField)) || sending || polling) return;
    const controller=new AbortController();
    polling = controller;
    let timedOut=false;
    const timeout=setTimeout(()=>{timedOut=true;controller.abort();},6000);
    const observed = job, observedToken = token, observedPreview = previewGeneration;
    try {
      const settings = draft ? '&'+new URLSearchParams({preview:1,...adjustment()}) : '';
      const diagnostics = $('diagnostics')?.open ? '&diagnostics=1' : '';
      const response = await fetch(route + '?token=' + token + settings + diagnostics,
        {cache:'no-store',signal:controller.signal});
      if (!response.ok) throw Error();
      const r = await response.json();
      if (controller.signal.aborted || document.hidden || sending || observed !== job ||
          observedToken !== token || (dialog && !dialog.open)) return;
      assignmentState=r;
      if (profile && (!opticsEdited || (reloadProfile && !r.busy && r.id === job))) {
        for (const [k,v] of Object.entries(r.profile)) {
          if (String(profile.elements[k].value)!==String(v)) profile.elements[k].value=v;
        }
        opticsEdited = false;
        reloadProfile = false;
      }
      $('sensor').textContent = tr(r.present ? 'AS7341 ready' : 'Sensor unavailable');
      $('cal-state').textContent = tr(r.calibrated ? 'Calibration OK' : 'Optical calibration required');
      if(!r.present) chartRoot?.replaceChildren();
      if($('sensor').dataset) $('sensor').dataset.ok=r.present;
      if($('cal-state').dataset) $('cal-state').dataset.ok=r.calibrated;
      currentSpool = r.placement;
      if (dialog && originalPlacement === null && Object.hasOwn(r,'placement')) originalPlacement=identity(currentSpool);
      const correctionChanged = savedCorrection?.revision !== r.correction?.revision;
      if (correctionChanged) {
        const submitted = submittedRevision !== null;
        submittedRevision = null;
        savedCorrection=r.correction; savedDetail=r.detail;
        if (correction && savedCorrection) {
          if (!draft || submitted) useSavedCorrection();
          else $('correction-status').textContent=tr('Settings changed. Cancel and edit again.');
        }
      }
      if ($('correction-save')) $('correction-save').disabled=!draft || r.busy ||
        submittedRevision !== null || draftRevision !== savedCorrection?.revision;
      if (observedPreview===previewGeneration)
        preview(r.present && r.calibrated && r.originalHex, r.present && r.calibrated && (draft ? r.previewHex : r.hex));
      if ($('preview-note')) $('preview-note').hidden=!draft;
      if ($('advanced-active')) $('advanced-active').hidden=!savedDetail?.enabled;
      if ($('snapshot')) $('snapshot').disabled=!r.snapshotId;
      if ($('reset-info')) $('reset-info').textContent =
        tr('Last reset reason (ESP32 code)') + ' ' + r.resetReason + (r.resetContext ? ' / '+r.resetContext : '');
      if (diagnostics) renderDiagnostics(r.activeOptics,r.lastMeasurement);
      $('measure').disabled = r.busy || !r.present;
      if (!r.present || !r.calibrated) show('');
      if (profile) {
        $('cal').disabled = r.busy || !r.present || (r.stage >= 0 && r.stage < 3);
        $('guide').hidden = !(r.stage >= 0 && r.stage < 3);
        if (!$('guide').hidden) $('instruction').textContent = tr(words[r.stage]);
        $('capture').disabled = r.busy || !r.present;
        $('cancel').disabled = r.busy;
      }
      if (job && r.id === job) {
        $('status').textContent = r.status==='Color measured' ? '' : tr(r.status);
        if (!r.busy && (seen !== job || correctionChanged)) {
          seen = job;
          if (r.hex && r.calibrated && r.present) show('#' + r.hex);
          if (r.raw) chart(r.raw);
        }
      } else if (job && r.id !== job) {
        job = 0; show(''); chartRoot?.replaceChildren();
        $('status').textContent = tr('Optical result no longer available');
      }
      if($('copy')) $('copy').disabled = r.busy || !current;
      $('edit').disabled = r.busy || !current;
      if ($('use')) $('use').disabled = r.busy || !current ||
        (originalPlacement !== null && originalPlacement!==identity(currentSpool));
      if ($('existing')) {
        paintAssignment();
      }
    } catch {
      if ((!controller.signal.aborted || timedOut) && !document.hidden && (!dialog || dialog.open)) {
        assignmentState=null;
        $('sensor').textContent = tr('Sensor unavailable');
        $('measure').disabled = true;
        show('');
      }
    } finally {
      clearTimeout(timeout);
      polling = null;
      if (observedPreview!==previewGeneration) refresh();
    }
  }
  show('');
  $('measure').disabled = true;
  refresh();
  setInterval(refresh,450);
  document.addEventListener('visibilitychange',()=>{
    if (document.hidden) polling?.abort();
    else refresh();
  });
  window.addEventListener('pagehide',()=>{
    polling?.abort();
    inventoryRequest?.controller.abort();
  });
})();
</script>)color");
  return h;
}

uint32_t number(WebServer& s, const char* field, uint32_t max) {
  const String v = s.arg(field);
  if (!v.length() || v.length() > 10) return UINT32_MAX;
  uint64_t n = 0;
  for (char c : v) {
    if (c < '0' || c > '9') return UINT32_MAX;
    n = 10 * n + (c - '0');
    if (n > max) return UINT32_MAX;
  }
  return n;
}
bool readCorrection(WebServer& s, Optical::Correction& value) {
  const String hue = s.arg("hue");
  const long degrees = hue.length() <= 3 ? hue.toInt() : 1;
  const auto saturation = number(s,"saturation",220), enabled = number(s,"enabled",1),
             brightness = number(s,"brightness",130);
  if (String(degrees) != hue || saturation == UINT32_MAX || enabled == UINT32_MAX ||
      brightness == UINT32_MAX) return false;
  value = {int(saturation),int(degrees),enabled == 1,int(brightness)};
  return Optical::correctionValid(value);
}
bool readColorProfile(WebServer& s, Optical::ColorProfile& value) {
  value=Color::colorProfile();
  if(!readCorrection(s,value.base)) return false;
  if(!s.hasArg("detail")) return true;
  const auto extra=number(s,"extra",180),yellow=number(s,"yellow",120),blue=number(s,"blue",130),
    green=number(s,"green",130),enabled=number(s,"detail",1);
  const String red=s.arg("red"),orange=s.arg("orange");
  if(extra==UINT32_MAX||yellow==UINT32_MAX||blue==UINT32_MAX||green==UINT32_MAX||enabled==UINT32_MAX||
     red.length()>3||orange.length()>3) return false;
  const int r=red.toInt(),o=orange.toInt();
  if(String(r)!=red||String(o)!=orange) return false;
  value.detail={int(extra),r,o,int(yellow),int(blue),int(green),enabled==1};
  return Optical::detailValid(value.detail);
}
FilamentColorEdit::Context readContext(WebServer& s) {
  FilamentColorEdit::Context context;
  context.placement = number(s,"placement",UINT32_MAX - 1);
  context.spool = int(number(s,"spool",INT32_MAX));
  context.filament = int(number(s,"filament",INT32_MAX));
  const String uid = s.arg("uid");
  if (uid.length() < sizeof context.uid) snprintf(context.uid,sizeof context.uid,"%s",uid.c_str());
  return context;
}
void correctionJson(JsonObject base, JsonObject detail, Optical::ColorProfile profile) {
  base["enabled"] = profile.base.enabled;
  base["saturation"] = profile.base.saturation;
  base["hue"] = profile.base.hue;
  base["brightness"] = profile.base.brightness;
  detail["enabled"] = profile.detail.enabled;
  detail["extra"] = profile.detail.saturation;
  detail["red"] = profile.detail.red;
  detail["orange"] = profile.detail.orange;
  detail["yellow"] = profile.detail.yellow;
  detail["blue"] = profile.detail.blue;
  detail["green"] = profile.detail.green;
}
void measurementColor(JsonObject stage, const char* hex, const uint8_t (&rgb)[3]) {
  char text[8];
  snprintf(text,sizeof text,"#%s",hex);
  stage["hex"] = String(text);
  auto channels=stage["rgb"].to<JsonArray>();
  for (auto v:rgb) channels.add(v);
}
void clippingJson(JsonObject stage, const Optical::RgbClipping& clipping) {
  constexpr const char* channels[] = {"r", "g", "b"};
  auto rgb = stage["rgb"].to<JsonObject>();
  for (unsigned i = 0; i < 3; ++i) {
    const auto channel = clipping[i];
    rgb[channels[i]] = channel == Optical::ChannelClipping::Low ? "low" :
                       channel == Optical::ChannelClipping::High ? "high" : "none";
  }
}
void clippingJson(JsonObject stage, const Optical::HsvClipping& clipping) {
  clippingJson(stage, clipping.rgb);
  stage["hsvSaturation"] = clipping.saturation;
  stage["hsvValue"] = clipping.value;
}
void rawChannelsJson(JsonObject raw, const Optical::Channels& values) {
  constexpr const char* names[]={"F1","F2","F3","F4","F5","F6","F7","F8","CLEAR","NIR"};
  for (unsigned i=0;i<10;++i) raw[names[i]]=values[i];
}
void opticalSettingsJson(JsonObject settings, Optical::Profile p) {
  settings["gainIndex"]=p.gain;
  settings["gainMultiplier"]=p.gain ? float(1u<<(p.gain-1)) : 0.5f;
  settings["integrationMsPerPass"]=p.ms;
  settings["ledCurrentMa"]=p.current;
  settings["ledEnabled"]=true;
  settings["medianSamples"]=3;
  settings["ceiling"]=Optical::ceiling(p);
}
void lastMeasurementJson(JsonObject json, const Color::Measurement& m) {
  json["id"]=m.result.id;
  json["durationMs"]=m.elapsedMs;
  json["status"]=m.result.status;
  rawChannelsJson(json["channels"].to<JsonObject>(),m.result.raw);
  opticalSettingsJson(json["as7341"].to<JsonObject>(),m.calibration.profile);
}
void measurementSnapshot(WebServer& s) {
  const auto& m=Color::lastMeasurement();
  const auto& r=m.result;
  if (!r.id) {s.send(404,"application/json","{}");return;}
  JsonDocument d;
  lastMeasurementJson(d.to<JsonObject>(),m);
  d["firmware"]=FW_VERSION;
  d["uptimeMs"]=m.uptimeMs;
  auto calibration=d["calibration"].to<JsonObject>();
  calibration["valid"]=m.calibration.valid;
  const char* references[]={"Empty","White","Black"};
  for (unsigned i=0;i<3;++i)
    rawChannelsJson(calibration[references[i]].to<JsonObject>(),m.calibration.reference[i]);
  auto profile=d["correction"].to<JsonObject>();
  correctionJson(profile["base"].to<JsonObject>(),profile["detail"].to<JsonObject>(),m.correction);
  if (r.originalHex[0]) {
    measurementColor(d["beforeCorrection"].to<JsonObject>(),r.originalHex,r.originalRgb);
    measurementColor(d["afterBase"].to<JsonObject>(),m.baseHex,m.baseRgb);
    measurementColor(d["afterDetail"].to<JsonObject>(),r.hex,r.rgb);
    auto clipping = d["rgbClipping"].to<JsonObject>();
    clippingJson(clipping["beforeCorrection"].to<JsonObject>(), m.originalClipping);
    clippingJson(clipping["afterBase"].to<JsonObject>(), m.baseClipping);
    clippingJson(clipping["afterDetail"].to<JsonObject>(), m.detailClipping);
  } else {
    d["beforeCorrection"]=nullptr;
    d["afterBase"]=nullptr;
    d["afterDetail"]=nullptr;
    d["rgbClipping"]=nullptr;
  }
  auto manual=d["manual"].to<JsonObject>();
  const char* origins[]={"lcd","web"};
  const char* colors[]={m.manualLcdHex,m.manualWebHex};
  for (unsigned i=0;i<2;++i) {
    if (colors[i][0]) {
      const uint32_t packed=strtoul(colors[i],nullptr,16);
      const uint8_t rgb[]={uint8_t(packed>>16),uint8_t(packed>>8),uint8_t(packed)};
      measurementColor(manual[origins[i]].to<JsonObject>(),colors[i],rgb);
    } else manual[origins[i]]=nullptr;
  }
  String body;
  serializeJson(d,body);
  s.sendHeader("Cache-Control","no-store");
  s.send(200,"application/json",body);
}
void routes(WebServer& s) {
  spectrumRoutes(s);
  s.on("/api/optics", HTTP_GET, [&s]() {
    if (!webRequire(s, webGateOpen(GATE_CONFIG) ? GATE_CONFIG : GATE_MAINT, "AS7341")) return;
    if (s.hasArg("snapshot")) {measurementSnapshot(s);return;}
    const auto& r = Color::result();
    const auto& measurement=Color::lastMeasurement();
    JsonDocument d;
    d["id"] = r.id;
    d["snapshotId"] = measurement.result.id;
    d["resetReason"] = int(esp_reset_reason());
    d["resetContext"] = crumbPrevious();
    d["status"] = r.status;
    d["present"] = Spectrum::reading().present;
    d["calibrated"] = Color::calibrated();
    d["busy"] = Color::busy() || Spectrum::reading().busy;
    d["stage"] = Color::calibrationStage(number(s,"token",UINT32_MAX - 1));
    const auto context = editionColorContext();
    d["placement"]["placement"] = context.placement;
    d["placement"]["spool"] = context.spool;
    d["placement"]["filament"] = context.filament;
    d["placement"]["uid"] = context.uid;
    if (context.matches(context)) {
      d["placement"]["vendor"] = sm_vendor_g;
      d["placement"]["material"] = sm_material_global;
      d["placement"]["name"] = sm_filament_name;
    }
    d["inventoryAllowed"] = webGateOpen(GATE_MAINT);
    if (const char* reason=editionColorBackendBlock()) d["inventoryBlock"] = reason;
    const auto p = Color::profile();
    auto options = d["correction"].to<JsonObject>();
    correctionJson(options,d["detail"].to<JsonObject>(),Color::colorProfile());
    options["revision"] = Color::correctionRevision();
    options["status"] = Color::correctionStatus();
    d["profile"]["gain"] = p.gain;
    d["profile"]["ms"] = p.ms;
    d["profile"]["current"] = p.current;
    d["ceiling"] = Optical::ceiling(p);
    if (s.hasArg("diagnostics")) {
      opticalSettingsJson(d["activeOptics"].to<JsonObject>(),p);
      if (measurement.result.id) lastMeasurementJson(d["lastMeasurement"].to<JsonObject>(),measurement);
      else d["lastMeasurement"]=nullptr;
    }
    if (r.hex[0] && Color::calibrated()) {
      d["hex"] = r.hex;
      d["originalHex"] = r.originalHex;
      Optical::ColorProfile preview;
      if (s.hasArg("preview") && readColorProfile(s,preview)) {
        uint8_t rgb[3];
        char hex[7];
        Optical::correctProfile(r.originalRgb,preview,rgb);
        Optical::hex(rgb,hex);
        d["previewHex"] = hex;
      }
    }
    if (r.rawValid) {
      auto raw = d["raw"].to<JsonArray>();
      for (unsigned i=0;i<8;++i) raw.add(r.raw[i]);
    }
    String body;
    serializeJson(d,body);
    s.sendHeader("Cache-Control", "no-store");
    s.send(200,"application/json",body);
  });
  s.on("/api/optics", HTTP_POST, [&s]() {
    const String action = s.arg("action");
    const bool inventory = action == "inspect-color" || action == "update-color" ||
                           action == "list-color-spools";
    const bool measurement = action == "measure" || action == "cancel-measure" || action == "note-manual-color";
    const auto gate = inventory || (measurement && !webGateOpen(GATE_CONFIG)) ? GATE_MAINT : GATE_CONFIG;
    if (!webRequire(s,gate,"AS7341")) return;
    if (otaWebUploadActive()) { s.send(409); return; }
    const auto token = number(s,"token",UINT32_MAX-1);
    if (action == "cancel-measure") {
      const auto id=number(s,"job",UINT32_MAX-1);
      if (id!=UINT32_MAX) Color::cancelMeasurement(id);
      s.send(200,"application/json","{}");
      return;
    }
    if (action == "note-manual-color") {
      const auto id=number(s,"job",UINT32_MAX-1);
      const String hex=s.arg("hex");
      if (!FilamentColorEdit::validHex(hex.c_str())) {s.send(400);return;}
      if (!Color::noteManualColor(id,hex.c_str(),Color::ManualSource::Web)) {s.send(409);return;}
      s.send(204);
      return;
    }
    if (action == "correction" || action == "correction-default") {
      Optical::ColorProfile value;
      if (action == "correction" && !readColorProfile(s,value)) { s.send(400); return; }
      const auto revision = number(s,"revision",UINT32_MAX-1);
      if (s.hasArg("revision") && revision == UINT32_MAX) {s.send(400);return;}
      if (!Color::setColorProfile(value,revision)) { s.send(409); return; }
      s.send(202,"application/json","{}");
      return;
    }
    uint32_t id = 0;
    if (inventory) {
      if (const char* reason=editionColorBackendBlock()) { s.send(409,"text/plain",reason); return; }
      if (action == "list-color-spools") {
        const auto offset=number(s,"offset",1000000), spool=number(s,"spool",INT32_MAX);
        const String name=s.arg("name");
        if (offset==UINT32_MAX || spool==UINT32_MAX || name.length()>64) { s.send(400); return; }
        id=editionListColorSpools(offset,int(spool),name.c_str());
      } else {
        FilamentColorEdit::Target target;
        target.source=FilamentColorEdit::Source::Web;
        target.measurement=number(s,"job",UINT32_MAX-1);
        const String mode=s.arg("mode"), hex=s.arg("hex");
        if (mode=="nfc") target.nfc=readContext(s);
        else if (mode=="inventory") {
          const auto spool=number(s,"spool",INT32_MAX);
          if (!spool || spool==UINT32_MAX) { s.send(400); return; }
          target.inventorySpool=int(spool);
        } else { s.send(400); return; }
        if (!target.measurement || target.measurement==UINT32_MAX || !FilamentColorEdit::validHex(hex.c_str())) {
          s.send(400); return;
        }
        if (action=="inspect-color") id=editionInspectColor(target,hex.c_str());
        else if (token && token!=UINT32_MAX) id=editionUpdateColor(target,token,hex.c_str());
      }
    }
    else if (action == "measure") id = Color::measure();
    else if (action == "begin") id = Color::beginCalibration();
    else if (action == "capture") id = Color::capture(token);
    else if (action == "discard") { Color::discard(token); s.send(200,"application/json","{}"); return; }
    else if (action == "reset") id = Color::configure({},true);
    else if (action == "profile") {
      const auto gain = number(s,"gain",10), ms = number(s,"ms",100), current = number(s,"current",10);
      if (gain != UINT32_MAX && ms != UINT32_MAX && current != UINT32_MAX)
        id = Color::configure({uint8_t(gain),uint8_t(ms),uint8_t(current)});
    }
    if (!id) { s.send(409); return; }
    s.send(202,"application/json",String("{\"id\":") + id + "}");
  });
}
}

String colorWizardWeb() { return panel(true); }
extern const WebPage PAGE_COLOR = {"/color", title, GATE_CONFIG, present, [](){ return panel(false); }, routes, false};
#endif
