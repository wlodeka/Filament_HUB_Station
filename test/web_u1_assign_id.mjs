import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/web/pages/page_u1.cpp', import.meta.url), 'utf8');
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];
assert.match(source, /"\/api\/u1\/assign-id", HTTP_POST,[^{]+\{\s*if \(!webRequire\(srv, GATE_CONFIG/);
for (const stock of [false, true]) {
  const elements = new Map(), posts = [];
  function el(id) {
    if (!elements.has(id)) elements.set(id, {
      dataset: {}, value: '', textContent: '', field: {},
      closest() { return this.field; }, replaceChildren() {},
      addEventListener(name, callback) { this[name] = callback; }
    });
    return elements.get(id);
  }
  let poll, delayed;
  const config = {stock, enabled:true, experimental_assign:true, channels:[],
    state:'paused', printer:'Online', inventory:'Online', has_data:true,
    origin:'http://u1.local:7125', bridge:'http://bridge.local:8095'};
  vm.runInNewContext(script, {
    document:{getElementById:el}, window:{}, setTimeout(fn) { poll = fn; },
    async fetch(path, options) {
      if (path === '/api/u1/status') return {ok:true, json:async () => config};
      assert.equal(path, '/api/u1/assign-id');
      assert.equal(options.method, 'POST');
      const body = JSON.parse(options.body);
      posts.push(body);
      if (delayed) await delayed;
      return {ok:true, json:async () => ({ticket:17, name:'<blue>', vendor:'Jayo',
        material:'PETG', color:'004FA6'})};
    }
  });
  await new Promise(setImmediate);
  const find = el('id-find'), confirm = el('id-confirm'), input = el('id-spool');
  el('id-head').value = '3';
  for (const raw of ['', '0', '-1', '1e3', '1234567']) {
    input.value = raw;
    await find.onclick();
  }
  assert.equal(posts.length, 0);
  input.value = '40';
  let release;
  delayed = new Promise(resolve => { release = resolve; });
  const result = find.onclick();
  input.value = '41';
  input.input();
  release();
  await result;
  assert.equal(confirm.hidden, true);
  input.value = '40';
  await find.onclick();
  await poll();
  assert.match(el('id-preview').textContent, /E3 .*#40 .*Jayo .*PETG .*<blue> .*#004FA6/);
  assert.equal(confirm.hidden, false);
  el('id-head').input();
  await confirm.onclick();
  assert.equal(posts.length, 2);
  await find.onclick();
  await Promise.all([confirm.onclick(), confirm.onclick()]);
  assert.deepEqual(posts, [...Array(3).fill({channel:3,spool_id:40}),
    {channel:3,spool_id:40,ticket:17}]);
  assert.equal(confirm.hidden, true);
}
console.log('PASS WebPanel ID preview, stale data, head change, polling and single confirmation');
