import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const file = readFileSync(new URL('../src/web/edition_polish_web.inc', import.meta.url), 'utf8');
const script = file.trim().replace(/^R"fhs_locale\(/, '').replace(/\)fhs_locale"$/, '');
const Node = { ELEMENT_NODE: 1, TEXT_NODE: 3 };
const node = text => ({nodeType: 3, data: text});
const heading = node('Snapmaker U1 configuration');
const dynamic = node('E0 assigned #7');
const code = node('Online');
code.parentElement = {closest: () => true};
const body = {nodeType: 1, childNodes: [heading, dynamic, code], matches: () => false, hasAttribute: () => false,
  closest: () => false};
heading.parentElement = dynamic.parentElement = body;
let observer;
const window = {};
const document = {documentElement: {lang: 'pl'}, body};
const api = {
  document, window, Node,
  MutationObserver: class { constructor(callback) { observer = callback; } observe() {} },
};
vm.runInNewContext(script, api);
assert.equal(heading.data, 'Konfiguracja Snapmaker U1');
assert.equal(dynamic.data, 'E0: przypisano #7');
assert.equal(code.data, 'Online');
dynamic.data = 'E2 assigned #14';
observer([{type: 'characterData', target: dynamic}]);
assert.equal(dynamic.data, 'E2: przypisano #14');
assert.equal(window.fhsLocale(' standby '), ' Bezczynna ');
assert.equal(window.fhsLocale('Unknown filament batch #XYZ'), 'Unknown filament batch #XYZ');
const english = {};
vm.runInNewContext(script, {...api, window: english, document: {...document, documentElement: {lang: 'en'}}});
assert.equal(english.fhsLocale, undefined);
console.log('PASS: Polish text, dynamic placeholders, mutation updates, protected data, English mode');
