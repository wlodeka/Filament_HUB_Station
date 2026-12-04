import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/web/edition_spools_web.cpp', import.meta.url), 'utf8');
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];
const storage = new Map();
const replies = [];
const requests = [];
const button = { disabled: false };
const status = { textContent: '' };
let fields = {
  vendor: 'Test', name: 'Test red', material: 'PLA', color: '#FF0000',
  diameter: '1.75', density: '1.24', weight: '1000', tare: '200', nozzle: '210', bed: '',
};
const controls = new Map();
const control = id => {
  if (!controls.has(id)) controls.set(id, { replaceChildren(...items) { this.items = items; } });
  return controls.get(id);
};
let submit, random = 0;
vm.runInNewContext(script, {
  window: {},
  document: {
    getElementById: id => id === 'fhs-create' ? {
      querySelector: () => button,
      addEventListener: (_, listener) => { submit = listener; },
    } : id === 'fhs-create-result' ? status : id === 'fhs-pad' ? null : control(id),
  },
  Option: class { constructor(text, value) { Object.assign(this, {text, value, dataset: {}}); } },
  FormData: class { [Symbol.iterator]() { return Object.entries(fields)[Symbol.iterator](); } },
  sessionStorage: {
    getItem: key => storage.get(key),
    setItem: (key, value) => storage.set(key, value),
    removeItem: key => storage.delete(key),
  },
  crypto: { getRandomValues: bytes => bytes.fill(++random) },
  setTimeout: run => run(),
  fetch: async (path, options) => {
    requests.push([path, options]);
    assert(replies.length, 'unexpected HTTP request');
    const [status, data] = replies.shift();
    return { status, ok: status < 300, text: async () => data, json: async () => data };
  },
});

const trigger = () => submit({ preventDefault() {} });
replies.push([202, { job: 1 }], [202, {}],
  [200, { ok: false, unconfirmed: true, filament_id: 4, message: 'Check Spoolman.' }]);
await trigger();
assert.match(status.textContent, /Filament #4/);
assert.equal(storage.size, 1);
const first = JSON.parse(requests[0][1].body);
assert.equal(first.color, 'FF0000');
assert.equal(first.weight, 1000);
assert.equal(first.nozzle, 210);
assert.equal('bed' in first, false);
assert.equal(requests.filter(([, opts]) => opts.method === 'POST').length, 1);

fields.weight = '900';
await trigger();
assert.match(status.textContent, /unresolved/);
assert.equal(requests.length, 3);

fields.weight = '1000';
replies.push([202, { job: 2 }], [200, { ok: true, spool_id: 14 }]);
await trigger();
assert.equal(JSON.parse(requests[3][1].body).key, first.key);
assert.match(status.textContent, /Spool #14 saved/);
assert.equal(storage.size, 0);

replies.push([202, { job: 3 }], [200, { ok: false, message: 'Spoolman rejected these values.' }]);
await trigger();
assert.notEqual(JSON.parse(requests[5][1].body).key, first.key);
assert.equal(storage.size, 0);
assert.equal(button.disabled, false);
replies.push([202, { job: 4 }], [200, { ok: true, vendors: ['Vendor A'] }]);
await control('fhs-load-vendors').onclick();
assert.equal(control('fhs-vendors').items[0].value, 'Vendor A');
replies.push([202, { job: 5 }], [200, { ok: true, filaments: [{ id: 8, name: 'Red' }], more: true }]);
await control('fhs-next').onclick();
assert.equal(control('fhs-filament').items[1].value, 8);
fields = { filament_id: '8', weight: '1000', tare: '200' };
replies.push([202, { job: 6 }], [200, { ok: true, spool_id: 15 }]);
await trigger();
const existing = JSON.parse(requests.at(-2)[1].body);
assert.equal(existing.filament_id, 8);
assert.equal('vendor' in existing, false);
assert.deepEqual(replies, []);
console.log('PASS: WebPanel wizard, partial result, retry ID, validation, and completed spool');
