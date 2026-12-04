import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/web/edition_spools_web.cpp', import.meta.url), 'utf8');
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];
const uidA = '6D:0B:15:40', uidB = '04:01:02:03:04:05:06';
const reading = (uid, placement, kind, options = {}) => ({
  uid, placement, kind, unknown: true, calibrated: true, stable: true, gross: 680, ...options,
});
const replies = [], posts = [], storage = new Map(), elements = new Map();
const node = id => {
  if (!elements.has(id)) elements.set(id, {addEventListener() {}});
  return elements.get(id);
};
const fields = {filament_id: '8', weight: '1000', tare: '200'};
const button = {};
const result = node('fhs-create-result');
let submit, refresh, random = 0;
let live = reading(uidA, 100, 'MIFARE Classic');
Object.assign(node('fhs-create'), {
  querySelector: () => button,
  addEventListener: (_, listener) => {submit = listener;},
  elements: {tare: {get value() {return fields.tare;}, addEventListener() {}}},
});
vm.runInNewContext(script, {
  document: {getElementById: node}, window: {},
  TypeError,
  FormData: class { [Symbol.iterator]() {return Object.entries(fields)[Symbol.iterator]();} },
  sessionStorage: {
    getItem: key => storage.get(key), setItem: (key, value) => storage.set(key, value),
    removeItem: key => storage.delete(key),
  },
  crypto: {getRandomValues: bytes => bytes.fill(++random)},
  setInterval: callback => {refresh = callback;},
  setTimeout: callback => callback(),
  fetch: async (url, options) => {
    if (url.endsWith('/pad')) return {ok: true, json: async () => ({...live})};
    if (url.endsWith('/spool')) {
      assert.equal(options.method, 'POST');
      posts.push(JSON.parse(options.body));
      return {ok: true, json: async () => ({job: posts.length})};
    }
    assert.match(url, /spool\?job=/);
    assert(replies.length);
    const reply = replies.shift();
    if (reply === 'disconnect') throw new TypeError('Failed to fetch');
    return {ok: true, status: 200, json: async () => reply};
  },
});
const trigger = () => submit({preventDefault() {}});
const link = node('fhs-pad-link'), measure = node('fhs-pad-measure'), confirm = node('fhs-pad-confirm');
await new Promise(setImmediate);
assert(link.checked && measure.checked);
assert.equal(node('fhs-pad-net').textContent, '480 g');
assert.equal(node('fhs-pad-type').textContent, 'MIFARE Classic');
live = {uid: ''};
await refresh();
await trigger();
assert.equal(posts.length, 0);
assert.match(result.textContent, /Confirm/);

live = reading(uidB, 101, 'NTAG', {calibrated: false, stable: false, gross: null});
await refresh();
assert.equal(confirm.hidden, false);
await trigger();
assert.equal(posts.length, 0);
confirm.onclick();
assert(measure.disabled && !measure.checked);
replies.push({ok:true, spool_id:10, linked:true});
await trigger();
assert.equal(posts[0].uid, uidB);
assert.equal(posts[0].measured, false);
assert.equal(posts[0].gross, undefined);
await refresh();
assert(!link.checked && !measure.checked);

live = reading(uidA, 102, 'MIFARE Classic');
await refresh();
fields.tare = '700';
await trigger();
assert.equal(posts.length, 1);
assert.match(result.textContent, /tare/);
fields.tare = '200';
replies.push({ok:false, spool_id:11, linked:true, unconfirmed:true, message:'Verify again.'});
await Promise.all([trigger(), trigger()]);
assert.equal(posts.length, 2);
const original = posts[1];
assert.deepEqual({uid:original.uid, measured:original.measured, gross:original.gross, nominal:original.weight},
  {uid:uidA, measured:true, gross:680, nominal:1000});
assert.match(result.textContent, /Spool #11 saved/);
assert.equal(storage.size, 1);

live = reading(uidB, 103, 'NTAG');
await refresh();
assert.equal(confirm.hidden, true);
confirm.onclick();
replies.push('disconnect');
await node('fhs-retry').onclick();
assert.deepEqual(posts[2], original);
assert.match(result.textContent, /Result unavailable/);
assert.equal(storage.size, 1);
live = reading(uidA, 104, 'MIFARE Classic', {unknown:false});
await refresh();
confirm.onclick();
replies.push({ok:true, spool_id:11, linked:true, weighed:true});
await node('fhs-retry').onclick();
assert.deepEqual(posts[3], {...original, placement:104});
assert.match(result.textContent, /Measured filament weight verified/);
assert.equal(storage.size, 0);
assert(!link.checked && !measure.checked);
assert.deepEqual(replies, []);
console.log('PASS: Web inventory mocks, NTAG and MIFARE, tag removal/change, invalid measurement, duplicate click and reconciliation');
