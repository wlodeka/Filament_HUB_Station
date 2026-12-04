import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/web/pages/page_firmware.cpp', import.meta.url), 'utf8');
const script = source.match(/<script>\s*\(\(\) => \{\s*const form = document.getElementById\('local-update'\);[\s\S]*?<\/script>/)[0]
  .slice('<script>'.length, -'</script>'.length);

const languages = {
  en: {
    sending: 'Uploading firmware file…',
    verifying: 'Upload finished. Waiting for the device to finish writing and verifying firmware…',
    interrupted: 'Connection lost. Check the firmware on the device before trying again.',
  },
  pl: {
    sending: 'Przesyłanie pliku firmware…',
    verifying: 'Plik przesłany. Urządzenie kończy zapis i weryfikację firmware…',
    interrupted: 'Utracono połączenie. Przed ponowieniem sprawdź wersję firmware na urządzeniu.',
  },
};

function setup(supported = true, language = 'en') {
  const progress = {hidden:true, removeAttribute() {delete this.value;}}, phase = {dataset:languages[language]}, button = {};
  const checkVersion = {hidden:true};
  const form = {action:'/update', querySelector:() => button, addEventListener(_, listener) {this.submit = listener;}};
  const elements = {'local-update':form, 'local-upload':progress, 'local-phase':phase, 'local-check-version':checkVersion};
  const requests = [], writes = [];
  class Xhr {
    upload = {};
    open(method, path) {this.method = method; this.path = path; requests.push(this);}
    send(data) {this.data = data;}
  }
  vm.runInNewContext(script, {
    document: {getElementById:id => elements[id], open() {}, close() {}, write:html => writes.push(html)},
    window: supported ? {XMLHttpRequest:Xhr} : {},
    XMLHttpRequest:Xhr,
    FormData: class {constructor(form) {this.form = form;}},
  });
  let intercepted = 0;
  const submit = () => form.submit({preventDefault() {++intercepted;}});
  return {progress, phase, button, form, requests, writes, submit, checkVersion, intercepted:() => intercepted};
}

const page = setup();
page.submit();
page.submit();
assert.equal(page.requests.length, 1);
const [request] = page.requests;
assert.equal(request.method, 'POST');
assert.equal(request.path, '/update');
assert.equal(request.data.form, page.form);
assert(!page.progress.hidden);
assert.equal(page.progress.value, undefined);
request.upload.onprogress({lengthComputable:false, loaded:1, total:4});
assert.equal(page.progress.value, undefined);
request.upload.onprogress({lengthComputable:true, loaded:1, total:4});
assert.equal(page.progress.value, 25);
request.upload.onload();
assert(page.progress.hidden);
assert.match(page.phase.textContent, /writing and verifying/);
request.responseText = '<p>Server accepted result</p>';
request.onload();
assert.deepEqual(page.writes, [request.responseText]);
for (const language of ['en', 'pl']) {
  for (const event of ['onerror', 'onabort', 'ontimeout']) {
    const offline = setup(true, language);
    offline.submit();
    assert.equal(offline.phase.textContent, languages[language].sending);
    offline.requests[0][event]();
    assert(offline.progress.hidden);
    assert.equal(offline.phase.textContent, languages[language].interrupted);
    assert(!offline.checkVersion.hidden);
    offline.submit();
    assert.equal(offline.requests.length, 1);
    assert.equal(offline.writes.length, 0);
  }
}
const legacy = setup(false);
legacy.submit();
assert.equal(legacy.intercepted(), 0);
assert.equal(legacy.requests.length, 0);
console.log('PASS: OTA upload bytes, server verdict, EN/PL interruption recovery, native fallback');
