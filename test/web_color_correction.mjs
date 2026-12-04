import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../src/web/color_web.cpp', import.meta.url), 'utf8');
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];
const element = () => ({style:{}, dataset:{}, children:[],
  append(...children){this.children.push(...children);},
  replaceChildren(...children){this.children=children;},
  querySelector() {return this.submit ??= {};},
  querySelectorAll() {return this.children.filter(child=>child?.type==='button');},
  addEventListener(name,fn){this[name+'Listener']=fn;},
  showModal(){this.open=true;},
  close(){this.open=false; this.closeListener?.();},
});
const ids = new Map([
  'profile','correction','status','correction-status','correction-default','before','after',
  'before-hex','after-hex','hex','sensor','cal-state','rgb','swatch','copy','edit','measure',
  'chart','cal','guide','capture','instruction','cancel','reset','review','update','existing',
  'existing-summary','existing-message','preview-note','correction-cancel','correction-save',
  'correction-section','advanced','advanced-active','profile-section',
  'diagnostics','diag-active','diag-empty','diag-last','diag-channel-section','diag-channels',
  'snapshot','snapshot-status','snapshot-text','snapshot-field','reset-info',
  'targets','target-note','target-back','target-cancel','nfc','nfc-info','stock','stock-rows','modes',
  'inventory','search','query','prev','next','proposal','old-swatch','new-swatch','old-hex','new-hex','linked','shared-warning',
].map(key=>['color-'+key,element()]));
const get = key => ids.get('color-'+key);
get('profile').elements = {gain:{},ms:{},current:{}};
const controls = get('correction').elements = {saturation:{},hue:{},enabled:{},brightness:{},detail:{},
  extra:{},red:{},orange:{},yellow:{},blue:{},green:{},
};
const detail = {enabled:false,extra:135,red:7,orange:10,yellow:95,blue:107,green:90};
get('correction-section').open=true;
get('advanced').open=false;
get('correction').reset = () => {
  controls.saturation.value=200; controls.hue.value=-30;
  controls.enabled.checked=true; controls.brightness.value=100;
  for (const [k,v] of Object.entries(detail)) {
    if(k==='enabled') controls.detail.checked=v;
    else controls[k].value=v;
  }
};
let poll, result;
const posts = [];
let responseBody = {};
let copied;
let holdNextRead=false, releaseRead;
let lastRead;
vm.runInNewContext(script, {
  document:{getElementById:id=>ids.get(id), createElement:element, addEventListener() {}},
  navigator:{clipboard:{writeText: async text=>{copied=text;}}},
  window:{addEventListener() {}}, URLSearchParams, AbortController, setInterval:fn=>{poll=fn;},
  setTimeout:(fn,delay)=>{if(delay===350)fn();}, clearTimeout() {},
  fetch:async (url,options)=>{
    if(url.startsWith('/api/edition/spool?job=')) return {ok:true,status:200,json:async()=>responseBody};
    if(url.endsWith('?snapshot=1')) return {ok:true,json:async()=>({
      id:5, channels:{F1:32,CLEAR:300,NIR:21}, manual:{lcd:null,web:null},
      afterDetail:{hex:'#DD0019',rgb:[221,0,25]},
      rgbClipping:{beforeCorrection:{rgb:{r:'none',g:'none',b:'none'}},afterBase:{hsvValue:true}},
    })};
    assert(url.startsWith('/api/optics'));
    if (options.method==='POST') posts.push(Object.fromEntries(options.body));
    else lastRead=new URLSearchParams(url.split('?')[1]);
    const data=result;
    if (holdNextRead) {
      holdNextRead=false;
      await new Promise(resolve=>{releaseRead=resolve;});
    }
    return {ok:true,json:async()=>data ?? result};
  },
});
result = {
  present:true, calibrated:true, busy:false, profile:{gain:7,ms:50,current:10}, stage:-1,
  correction:{enabled:true,saturation:200,hue:-30,brightness:100,revision:0,status:''},
  detail,
  originalHex:'DD6C27',hex:'DD0019',
};
await new Promise(setImmediate);
assert(controls.enabled.checked);
assert.equal(controls.saturation.value,200);
assert.equal(get('before-hex').textContent,'#DD6C27');
assert.equal(get('after-hex').textContent,'#DD0019');
controls.brightness.value=115;
result.previewHex='FF0019';
get('correction').oninput();
await new Promise(setImmediate);
assert.equal(get('after-hex').textContent,'#FF0019');
assert.equal(get('preview-note').hidden,false);
assert.equal(get('before-hex').textContent,'#DD6C27');
assert.equal(posts.length,0);
holdNextRead=true;
const stale= poll();
const readBefore=lastRead;
await poll();
assert.equal(lastRead,readBefore,'periodic analyzer polling must not overlap a slow request');
get('advanced').open=true;
controls.yellow.value=110;
result={...result,previewHex:'FF0020'};
get('correction').oninput();
releaseRead();
await stale;
await new Promise(setImmediate);
assert.equal(lastRead.get('yellow'),'110');
assert.equal(get('after-hex').textContent,'#FF0020');
get('advanced').open=false;
assert.equal(controls.yellow.value,110);
assert.equal(posts.length,0);
controls.enabled.checked = false;
get('correction').onsubmit({preventDefault(){}});
await new Promise(setImmediate);
assert.deepEqual(posts[0],{action:'correction',saturation:'200',hue:'-30',enabled:'0',brightness:'115',
  detail:'0',extra:'135',red:'7',orange:'10',yellow:'110',blue:'107',green:'90',revision:'0'});
result = {...result,hex:'DD6C27',correction:{...result.correction,enabled:false,revision:1,status:'Color correction saved'}};
await poll();
assert.equal(get('after-hex').textContent,'#DD6C27');
assert.equal(get('preview-note').hidden,true);
assert.equal(get('correction-status').textContent,'Color correction saved');
get('correction-default').onclick();
await new Promise(setImmediate);
assert.equal(posts.length,1);
assert(controls.enabled.checked);
result={...result,correction:{...result.correction,revision:2,saturation:175},detail:{...detail,enabled:true}};
await poll();
assert.equal(controls.saturation.value,200);
assert(get('correction-save').disabled);
get('correction').onsubmit({preventDefault(){}});
assert.equal(posts.length,1);
get('correction-cancel').onclick();
await new Promise(setImmediate);
assert.equal(controls.saturation.value,175);
assert(!controls.enabled.checked);
assert.equal(get('advanced-active').hidden,false);
assert(!get('advanced').open);
controls.saturation.value=180;
get('correction').oninput();
await new Promise(setImmediate);
get('correction-section').open=false;
get('correction-section').ontoggle();
await new Promise(setImmediate);
get('correction-section').open=true;
get('correction-section').ontoggle();
await new Promise(setImmediate);
assert.equal(controls.saturation.value,175);
assert.equal(get('preview-note').hidden,true);
get('diagnostics').open=true;
const activeOptics={gainMultiplier:64,integrationMsPerPass:50,ledCurrentMa:10,ledEnabled:true,medianSamples:3};
const lastOptics={...activeOptics,gainMultiplier:32,ledCurrentMa:8};
result={...result,profile:{gain:7,ms:50,current:10},activeOptics,
  lastMeasurement:{as7341:lastOptics,durationMs:303,status:'Color measured',channels:{F1:32,CLEAR:300,NIR:21}}};
await poll();
assert.equal(lastRead.get('diagnostics'),'1');
assert.equal(get('diag-active').children[1].textContent,'64×');
assert.equal(get('diag-last').children[1].textContent,'32×');
assert.equal(get('diag-last').children[11].textContent,
  (303/1000).toLocaleString(undefined,{maximumFractionDigits:3})+' s');
assert.equal(get('diag-channels').children[1].children[0].textContent,'CLEAR');
result={...result, id:5, snapshotId:5, inventoryAllowed:true, placement:{placement:23,uid:'04:A1',spool:4,filament:6}};
await get('measure').onclick();
await poll();
assert(!get('snapshot').disabled);
await get('snapshot').onclick();
assert.equal(JSON.parse(copied).afterDetail.hex,'#DD0019');
assert.equal(JSON.parse(copied).manual.web,null);
assert.equal(JSON.parse(copied).rgbClipping.afterBase.hsvValue,true);
assert.equal(get('snapshot-text').value,copied);
const flush=()=>new Promise(setImmediate);
responseBody={ok:true,token:18,spool:4,name:'PETG',next:'DD6C27',old:'AAAAAA',count:3};
get('review').onclick();
get('nfc').onclick();
await flush();
await poll();
assert.equal(get('proposal').hidden,false);
assert.match(get('shared-warning').textContent,/all linked spools/);
result.placement={...result.placement,placement:24};
await poll();
assert(get('proposal').hidden);
const sent=posts.length;
await get('update').onclick();
assert.equal(posts.length,sent);
get('nfc').onclick();
await flush();
responseBody={ok:true,message:'Filament color updated'};
get('update').onclick();
await flush();
assert.equal(posts.at(-1).action,'update-color');
assert.equal(posts.at(-1).token,'18');
assert.equal(posts.at(-1).placement,'24');
assert.equal(get('existing-message').textContent,'Filament color updated');
result={...result,placement:{placement:0,uid:'',spool:0,filament:0}};
await poll();
assert(!get('review').disabled);
get('review').onclick();
assert(get('nfc').disabled);
responseBody={ok:true,spools:[{id:21,name:'PLA Sunset',vendor:'Vendor',material:'PLA',color:'DEA09E'}]};
get('stock').onclick();
await flush();
assert.equal(posts.at(-1).action,'list-color-spools');
responseBody={ok:true,token:19,spool:21,name:'PLA Sunset',old:'DEA09E',next:'DD6C27',count:2};
get('stock-rows').children[0].onclick();
await flush();
assert.equal(posts.at(-1).mode,'inventory');
assert.equal(posts.at(-1).spool,'21');
assert.equal(posts.at(-1).uid,undefined);
assert.equal(get('new-hex').textContent,'#DD6C27');
get('target-cancel').onclick();
assert.equal(posts.filter(post=>post.action==='update-color').length,1);
result = {...result, present:false};
await flush();
await poll();
assert.equal(get('before-hex').textContent,'—');
console.log('PASS WebPanel: base/advanced drafts, latest preview, revision conflict, optics comparison and snapshot');
