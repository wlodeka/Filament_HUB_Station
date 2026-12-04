import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/web/color_web.cpp', import.meta.url), 'utf8');
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];
const element = () => ({
  style: {}, append() {}, replaceChildren() {}, value: '', disabled: false,
});
const ids = new Map(['dialog','hex','sensor','cal-state','rgb','swatch','copy','edit','use','measure',
  'entry','open','close','chart','status','tool'].map(id => ['color-'+id,element()]));
const dialog = ids.get('color-dialog');
dialog.open = false;
dialog.showModal = () => {dialog.open = true;};
let onClose;
dialog.addEventListener = (name,fn) => {if(name==='close') onClose=fn;};
dialog.close = () => {dialog.open = false; onClose();};
const input = {value:'#808080', closest:() => element(), dispatchEvent() {}};
ids.set('fhs-create',{elements:{color:input}});
const get = id => ids.get('color-'+id);
let poll, result, post = 0;
const requests = [];
vm.runInNewContext(script, {
  document: {getElementById:id=>ids.get(id), createElement:element, addEventListener() {}},
  Event: class {},
  window: {addEventListener() {}, fhsLocale:text=>text === 'Optical calibration required' ? 'Wymagana kalibracja optyczna' : text},
  setInterval: fn => {poll = fn;},
  URLSearchParams, AbortController, setTimeout, clearTimeout,
  fetch: async (url,options) => {
    requests.push(url);
    if (options.method === 'POST') {
      if (options.body.get('action')==='cancel-measure') {
        assert(Number(options.body.get('job'))>0);
        return {ok:true,json:async()=>({})};
      }
      assert.equal(options.body.get('action'),'measure');
      return {ok:true,json:async()=>({id:++post})};
    }
    return {ok:true,json:async()=>result};
  },
});
result = {present:true,calibrated:false,busy:false,id:0};
get('open').onclick();
await new Promise(setImmediate);
assert(get('use').disabled);
assert.equal(get('cal-state').textContent,'Wymagana kalibracja optyczna');
await get('measure').onclick();
result = {present:true,calibrated:false,busy:false,id:1,status:'Optical calibration required',hex:'FA1234'};
await poll();
assert(get('use').disabled);
assert.equal(input.value,'#808080');
await get('measure').onclick();
result = {present:true,calibrated:true,busy:false,id:2,status:'Color measured',hex:'FA1234',
  raw:[12,10,20,20,25,30,40,50],ceiling:18000};
await poll();
assert.equal(get('hex').textContent,'#FA1234');
assert.equal(input.value,'#808080');
result = {...result,originalHex:'FA1234',hex:'FA0015',correction:{revision:1}};
await poll();
assert.equal(get('hex').textContent,'#FA0015');
assert.equal(input.value,'#808080');
get('edit').value='#1200ab';
get('edit').oninput();
get('use').onclick();
assert.equal(input.value,'#1200AB');
assert(!dialog.open);
assert(requests.every(path=>path.startsWith('/api/optics')));
get('open').onclick();
await new Promise(setImmediate);
await get('measure').onclick();
result = {present:false,calibrated:true,busy:false,id:3,status:'Spectral measurement failed'};
await poll();
assert(get('use').disabled && get('measure').disabled);
assert.equal(input.value,'#1200AB');
console.log('PASS optical wizard: uncalibrated, measured, edited, explicit HEX transfer, disconnected');
