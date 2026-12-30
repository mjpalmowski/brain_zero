import { chromium } from 'playwright';
import fs from 'node:fs';
import assert from 'node:assert/strict';
import { parse, checksum } from './core/rvsc.mjs';
import { FIELDS, fieldState, readValue, buildDraft, gridProfileOptions } from './core/catalog.mjs';

import {gunzipSync} from 'node:zlib';
const [snapshot,testPlan]=process.argv.slice(2);
if(!snapshot || !testPlan) throw Error('Provide a private simulator .rvsc and the test plan. No network device is used.');
const html=gunzipSync(fs.readFileSync(new URL('./editor.html.gz',import.meta.url)));
const data=fs.readFileSync(snapshot);
const file=parse(Uint8Array.from(data));
const controls=FIELDS.filter(f=>fieldState(file,f).editable);
const trials=JSON.parse(fs.readFileSync(testPlan,'utf8')).filter(t=>t.rows.length);
assert.equal(file.firmware,2623563);
assert.equal(controls.length,39);
const browser=await chromium.launch({channel:'chrome',headless:true});
try {
  const page=await browser.newPage({viewport:{width:393,height:786}});
  const errors=[], unexpected=[], covered=new Set();
  page.on('pageerror',e=>errors.push(e.message));
  let mode='', writes=0, uploaded='', reads=0;
  let snapshotBytes=data;
  const change=buildDraft(file,{charge_current:47});
  page.on('dialog',d=>mode && d.type()==='confirm' ? d.accept() : d.dismiss());
  await page.route('**/*',route=>{
    const req=route.request(),url=new URL(req.url());
    if(url.origin!=='http://127.0.0.1:48888') return route.abort();
    const request=req.method()+' '+url.pathname;
    const ok=json=>route.fulfill({json});
    if (mode && request.includes('/api/upload')) {
      if(request==='GET /api/upload')
        return ok(uploaded ? {busy:false,state:'done',file:{name:uploaded}} : {state:'empty'});
      if(request==='POST /api/upload'){
        const body=req.postDataBuffer();
        assert(body.includes(Buffer.from(change.bytes)));
        uploaded=body.toString('latin1').match(/filename="(zb-\d+\.rvsc)"/)[1];
        return ok({file:{name:uploaded},state:'loaded',bus:{master:true},check:{
          ok:true,done:true,protected:false,assistants:false,restart:change.restart,
          settings:mode==='mismatch'?[]:change.changes.map(c=>[c.id,c.rawFrom,c.rawTo])}});
      }
      if(request==='POST /api/upload/write'){writes++;return ok({ok:true});}
      if(request==='POST /api/upload/clear'){uploaded='';return ok({ok:true});}
    }
    switch(request) {
      case 'GET /configure':return route.fulfill({body:html,contentType:'text/html; charset=utf-8'});
      case 'POST /api/settings/read':return route.fulfill({json:{ok:true}});
      case 'GET /api/settings':return route.fulfill({json:{active:false,done:true,file:true,serial:file.serial,firmware:2623563}});
      case 'GET /api/settings.rvsc':{
        const edited=mode==='success' && writes || mode==='stale' && reads>0;
        reads++;
        return route.fulfill({body:edited?Buffer.from(change.bytes):snapshotBytes,contentType:'application/octet-stream'});
      }
      default:unexpected.push(request);return route.abort();
    }
  });
  page.setDefaultTimeout(3600);
  for(const trial of trials) {
    await page.goto('http://127.0.0.1:48888/configure');
    await page.click('#read');
    await page.waitForSelector('#editor');
    const actual=await page.locator('[id^=field-]').evaluateAll(els=>els.map(e=>[e.id.slice(6),e.type==='checkbox'?e.checked:e.value]));
    assert.equal(actual.length,39);
    for(const [key,val] of actual){
      const field=controls.find(f=>f.key===key);
      assert(field);
      const raw=readValue(file,field);
      assert(val===raw || (raw===null ? val==='' : Math.abs(Number(val)-raw)<1e-7),key+' initial value');
    }
    for(const [k,v] of Object.entries(trial.set)){
      const el=page.locator('#field-'+k);
      assert.equal(await el.count(),1,k);
      await el.evaluate((el,v)=>{
        el.closest('details').open=true;
        if(el.type==='checkbox')el.checked=v; else el.value=v===null?'':String(v);
        el.dispatchEvent(new Event('change',{bubbles:true}));
      },v);
      const got=await el.evaluate(el=>el.type==='checkbox'?el.checked:el.value);
      assert(typeof v==='boolean'?got===v:Math.abs(Number(got)-v)<1e-6,k+' edited '+got+' expected '+v);
      assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true,k+' overflow');
      covered.add(k);
    }
    const plan=buildDraft(file,trial.set);
    await page.click('#preview');
    assert(await page.isVisible('#review'),trial.name+' '+await page.textContent('#status'));
    assert.equal(await page.isVisible('#grid-password'),plan.protected);
    assert(await page.locator('#review .field').count()>=trial.rows.length);
    await page.click('#apply'); // confirm dialog is always dismissed
    await page.click('#back');
    await page.click('#reset');
    assert(await page.isDisabled('#preview'));
    console.log(trial.name,trial.rows.length,'controls, grid authorisation',plan.protected);
  }
  assert.equal(covered.size,39);
  assert.equal(writes,0);
  console.log('39/39 initial values, edits, reviews, cancel and reset. No write requests.');
  // Repeat the profile-switch failure using real catalogue defaults. Change
  // AUX1 first so both profile-specific aliases genuinely need comparison.
  const ukAux='grid_aux_feed_disable', deAux='grid_UseAux1AsFeedInDisableCheckbox';
  const auxLabel='Use AUX1 as disable feed-in signal';
  const voltage='Rise-in-voltage protection U>', frequency='Start P(f) frequency';
  const germany=buildDraft(file,{grid_code:5}).file;
  async function loadProfile(source) {
    snapshotBytes=Buffer.from(source.bytes);
    await page.goto('http://127.0.0.1:48888/configure');
    await page.click('#read');
    await page.click('#gridsettings summary');
  }
  async function previewProfile(code) {
    await page.selectOption('#field-grid_code',String(code));
    const hints=await page.locator('#gridsettings .changed').allTextContents();
    assert(!hints.some(t=>/214748|76\.29|152\.6|127\.5/.test(t)),hints.join(', '));
    await page.click('#preview');
    assert(await page.isVisible('#grid-password'));
    assert(await page.isVisible('#review .warn'));
    const rows=await page.locator('#review .field').evaluateAll(els=>els.map(el=>[
      el.querySelector('strong').textContent,el.querySelector('.changed').textContent
    ]));
    assert(!/214748|76\.29|152\.6|127\.5/.test(JSON.stringify(rows)),JSON.stringify(rows));
    assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true);
    return rows;
  }
  for(const [source,aux,code] of [[file,ukAux,5],[germany,deAux,2]]){
    await loadProfile(buildDraft(source,{[aux]:false}).file);
    const rows=await previewProfile(code);
    const result=new Map(rows);
    assert.equal(result.size,rows.length,'duplicate review label');
    assert.equal(result.get(auxLabel),'Disabled → Enabled');
    assert.equal(result.get(voltage),code===5?'Inactive → 253 V':'253 V → Inactive');
    assert.equal(result.get(frequency),code===5?'50.4 Hz → Inactive':'Inactive → 50.4 Hz');
    assert(rows.every(([,value])=>!value.startsWith('Word 130 ')),'voltage spans two words');
    assert(rows.some(([,value])=>value.startsWith('Word 128 ')));
    assert(rows.some(([,value])=>value.startsWith('Word 191 ')));
    await page.click('#back');
    await page.click('#reset');
    assert.equal(await page.inputValue('#field-grid_code'),String(source.settings[81].raw));
    assert.equal(await page.locator('#gridsettings .changed').count(),0);
  }
  await loadProfile(file);
  const unchanged=await previewProfile(5);
  assert(!new Map(unchanged).has(auxLabel),'unchanged AUX1');
  const choices=gridProfileOptions(file).filter(p=>!p.disabled && !p.acknowledgement && p.value!==file.settings[81].raw);
  for (const profile of choices) {
    await page.click('#back');
    await page.click('#reset');
    await page.selectOption('#field-grid_code',String(profile.value));
    const target=buildDraft(file,{grid_code:profile.value}).file;
    const keys=FIELDS.filter(f=>f.gridControl && fieldState(target,f).editable).map(f=>f.key);
    const shown=await page.locator('#gridsettings [id^=field-grid_]').evaluateAll(els=>els.map(el=>el.id.slice(6)));
    assert.deepEqual(shown,['grid_code',...keys],profile.label);
    await page.click('#preview');
    assert(await page.isVisible('#grid-password'),profile.label);
    assert(!(await page.textContent('#review')).match(/214748\.4 V|NaN|undefined/),profile.label);
  }
  console.log(choices.length,'direct UK profile transitions rendered and reviewed.');
  assert.equal(writes,0);
  snapshotBytes=data;
  console.log('UK ↔ Germany, draft hints, active values, AUX1 aliases, multiword voltage and reset passed.');

  for(mode of ['stale','mismatch','success','wrong-readback']){
    uploaded='';writes=reads=0;
    await page.goto('http://127.0.0.1:48888/configure');
    await page.click('#read');
    await page.click('#charger summary');
    await page.fill('#field-charge_current','47');
    await page.locator('#field-charge_current').blur();
    await page.click('#preview');
    await page.click('#apply');
    await page.waitForFunction(()=>/verified by fresh|Read again to check/.test(document.querySelector('#status').textContent));
    const status=await page.textContent('#status');
    assert.equal(status.includes('Settings verified'),mode==='success',status);
    assert.equal(writes,['stale','mismatch'].includes(mode)?0:1);
    assert.equal(uploaded,'');
    console.log('Mock HTTP only',mode,'simulated writes',writes);
  }
  // A readable file with unrecognised descriptors cannot open the editor.
  mode='';
  const unknown=Uint8Array.from(file.bytes);
  const schema=file.sections.at(-2);
  const view=new DataView(unknown.buffer);
  const offset=schema.payloadAt;
  assert(Number.isInteger(offset));
  unknown[offset+12]^=1;
  view.setUint32(schema.next-4,checksum(unknown.slice(schema.start,schema.next-4)),true);
  assert.equal(parse(unknown).firmware,file.firmware);
  snapshotBytes=Buffer.from(unknown);
  await page.goto('http://127.0.0.1:48888/configure');
  await page.click('#read');
  await page.waitForFunction(()=>document.getElementById('status').innerText.includes('verified editing profile'));
  assert(!await page.isVisible('#editor'));
  assert.deepEqual(unexpected,[]);
  assert.deepEqual(errors,[]);
} finally {await browser.close();}
