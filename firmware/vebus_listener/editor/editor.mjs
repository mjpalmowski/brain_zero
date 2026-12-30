import { S3 } from './core/s3.mjs';
import { FIELDS, fieldState, fieldOptions, fieldUnit, readValue, display, limits,
  editDraft, draftFile, buildDraft } from './core/catalog.mjs';
import { authorizeFile } from './core/authorization.mjs';
import { gridDefinition, gridDeviceSupported } from './core/grid-editor.mjs';
import { settingsEditorProfile } from './core/settings-editor-profiles.mjs';

const $ = id => document.getElementById(id);
function node(tag, text, cls) {
  const n = document.createElement(tag);
  if (text != null) n.textContent = text;
  if (cls) n.className = cls;
  return n;
}
const client = new S3(location.origin, {fetchImpl: async (url, init) => {
  const res = await fetch(url, {...init, credentials:'same-origin', cache:'no-store'});
  if (res.status === 401) throw Error('Session expired. Sign in again and read the inverter.');
  return res;
}});
const groups = {general:'General', charger:'Charger', inverter:'Inverter', battery:'Battery', ac:'AC input', gridsettings:'Grid profile'};
let base, draft = {}, busy = false;

function status(message, error=false) {
  $('status').replaceChildren();
  if (message) $('status').append(node('p',message,error?'warn':'muted'));
}
function progress({message,percent}) {
  status(message);
  $('progress').value = percent || 0;
}
function lock(value) {
  busy = value;
  $('progress').hidden = !busy;
  $('read').disabled = busy;
  $('start').hidden = busy || !!base;
}
async function read() {
  if (busy) return;
  if (Object.keys(draft).length && !confirm('Discard your edits and read again?')) return;
  base = null; draft = {};
  $('editor').hidden = $('actions').hidden = $('review').hidden = true;
  $('summary').textContent = 'VE.Bus · Wi-Fi';
  status('Reading inverter…'); lock(true);
  try {
    const {file} = await client.read(progress);
    checkDevice(file);
    base = file;
    status(''); render();
  } catch(e) { status(e.message,true); }
  finally { lock(false); }
}

function checkDevice(file) {
  // Check the actual device schema on every read. Preserve the controller's
  // independent model, layout, master, authorisation and write preflights.
  const standalone = [47,1,1,1,0,0,0,0,0,0];
  const reference = file.firmware === 2623563 && gridDeviceSupported(file) &&
    file.unitInfo.every((byte,i)=>i===8 ? [224,240].includes(byte) : byte===standalone[i]);
  if (!reference && !settingsEditorProfile(file))
    throw Error('This inverter or layout does not have a verified editing profile. Use Configuration files for available backup and import options.');
}
function fmt(file,f,value) {
  const option = fieldOptions(file,f)?.find(o => o.value===value);
  return option?.label ?? display(value,fieldUnit(file,f));
}

// Grid profiles reuse words for unrelated quantities. Only decode a control
// in a profile that exposes it. Some equivalent switches (e.g. AUX1) have
// different catalogue keys, so match those by their actual bit and polarity.
function activeGrid(file,controls) {
  const fields = new Map();
  for (const f of controls) {
    if (!f.gridControl) continue;
    const def = gridDefinition(file,f.gridControl);
    const key = def.type === 'TSettingCheckBox' && def.bindings.length === 1
      ? JSON.stringify([f.label,def.bindings[0].id,def.bindings[0].mask,!!def.inverted])
      : f.key;
    fields.set(key,f);
  }
  return fields;
}

function editable(file) {
  return FIELDS.filter(f=>f.group in groups && fieldState(file,f).editable);
}

function gridComparison(before,after,controls) {
  const old = activeGrid(before,editable(before)), current = activeGrid(after,controls);
  const pairs = new Map();
  for (const [key,f] of current) pairs.set(f,{before:old.get(key),after:f});
  for (const [key,f] of old) if (!current.has(key)) pairs.set(f,{before:f});
  return pairs;
}

function change(f, value, el) {
  if (busy) return;
  const proposed = editDraft(base,draft,f.key,value);
  if (proposed.$pending?.[f.key]) {
    el.setCustomValidity(proposed.$pending[f.key]);
    el.reportValidity();
    $('preview').disabled = true;
    return;
  }
  draft = proposed;
  status('');
  render();
}

function field(file,f,previous) {
  const value = readValue(file,f), options = fieldOptions(file,f);
  const id = 'field-'+f.key;
  const box = node('div',null,'field'), label = node('label',f.label);
  label.htmlFor = id;
  const el = node(options?'select':'input');
  el.id = id;
  box.append(label);
  if (options) {
    for (const opt of options) {
      const option = new Option(opt.label,String(opt.value),false,opt.value===value);
      option.disabled = !!opt.disabled;
      el.add(option);
    }
    el.onchange = () => change(f,Number(el.value),el);
    box.append(el);
  } else if (typeof value === 'boolean') {
    el.type = 'checkbox'; el.checked = value;
    label.className='check'; label.prepend(el);
    el.onchange = () => change(f,el.checked,el);
  } else {
    const unit = fieldUnit(file,f), {min,max,step} = limits(file,f);
    el.type='number'; el.step='any'; el.inputMode='decimal';
    if (value != null) el.value=String(Number(value.toFixed(8)));
    if (f.nullable) el.placeholder='Disabled';
    el.oninput=()=>el.setCustomValidity('');
    el.onchange=()=>{
      if(el.validity.badInput || (!f.nullable && el.value==='')) {
        el.setCustomValidity('Enter a value.'); el.reportValidity(); $('preview').disabled=true; return;
      }
      change(f,el.value===''?null:Number(el.value),el);
    };
    box.append(el,node('small',display(min)+' – '+display(max,unit)+(typeof step==='number'?' · Step '+display(step):'')+(f.nullable?' · Clear to disable':'')));
  }
  if (!previous) box.append(node('small','Newly active','changed'));
  else {
    const old = readValue(base,previous);
    if (value !== old) box.append(node('small','Was '+fmt(base,previous,old),'changed'));
  }
  if (f.help) box.append(node('small',f.help));
  return box;
}

function render() {
  const opened = new Set([...document.querySelectorAll('details[open]')].map(e=>e.id));
  const file = draftFile(base,draft);
  const fields = editable(file), grid = gridComparison(base,file,fields);
  const dirty = Object.keys(draft).length>0;
  $('start').hidden = $('review').hidden = true;
  $('review').replaceChildren();
  $('actions').hidden = $('editor').hidden = false;
  $('summary').textContent='VE.Bus · Firmware '+base.firmware+' · '+base.serial;
  $('count').textContent=fields.length+' editable settings'+(dirty?' · Unsaved':'');
  $('groups').replaceChildren();
  for (const [key,name] of Object.entries(groups)) {
    const items=fields.filter(f=>f.group===key);
    if (!items.length) continue;
    const panel=node('details'), heading=node('summary',name);
    panel.id=key; panel.open=opened.has(key);
    heading.append(node('span',items.length));
    panel.append(heading,...items.map(f=>field(file,f,f.gridControl ? grid.get(f).before : f)));
    $('groups').append(panel);
  }
  $('reset').disabled = false;
  $('preview').disabled = !dirty;
}
function review() {
  if (busy || !base) return;
  for (const el of document.querySelectorAll('input:invalid')) {
    el.closest('details').open=true;
    el.reportValidity(); return;
  }
  let plan;
  try {
    plan=buildDraft(base,draft);
    if (!plan.changes.length) throw Error('No settings have changed.');
  } catch(e) { status(e.message,true); window.scrollTo(0,0); return; }
  $('editor').hidden = $('actions').hidden = true;
  const panel=$('review');
  panel.hidden=false;
  status('');
  panel.replaceChildren(node('h2','Review changes'),node('p','No settings have been written.'));
  // One EEPROM word can carry multiple switches. Show each switch, the
  // derived thresholds, and any additional stored words changed by the editor.
  const described=new Set(), grid=gridComparison(base,plan.file,editable(plan.file));
  for (const f of FIELDS) {
    if (!(f.group in groups)) continue;
    if (f.gridControl && !grid.has(f)) continue;
    if (!f.gridControl && !fieldState(base,f).editable && !fieldState(plan.file,f).editable) continue;
    const {before,after}=grid.get(f) || {before:f,after:f};
    const from=before && readValue(base,before), to=after && readValue(plan.file,after);
    if (before && after && from===to && fieldUnit(base,before)===fieldUnit(plan.file,after)) continue;
    const row=node('div',null,'field');
    const left=before ? fmt(base,before,from) : 'Inactive';
    const right=after ? fmt(plan.file,after,to) : 'Inactive';
    row.append(node('strong',f.label),node('p',left+' → '+right,'changed'));
    if (f.gridControl) {
      for (const [file,control] of [[base,before],[plan.file,after]]) {
        if (control) for (const b of gridDefinition(file,control.gridControl).bindings) described.add(b.id);
      }
    } else described.add(f.id);
    panel.append(row);
  }
  for (const change of plan.changes.filter(c=>!described.has(c.id))) {
    const row=node('div',null,'field');
    row.append(node('strong',change.label),node('p','Word '+change.id+' · '+change.rawFrom+' → '+change.rawTo,'changed'));
    panel.append(row);
  }
  if (plan.restart) panel.append(node('p','The inverter will restart. AC output may be interrupted.','warn'));
  const password=node('input');
  if (plan.protected) {
    const label=node('label','Grid password required');
    password.type='password'; password.autocomplete='off'; password.id='grid-password'; label.htmlFor=password.id;
    panel.append(label,password,node('small','Use a trusted local network. This connection uses HTTP.'));
  }
  const back=node('button','Back to edits'), apply=node('button','Apply settings','primary'), line=node('div',null,'row');
  back.id='back'; apply.id='apply'; line.append(back,apply); panel.append(line);
  back.onclick=()=>{status(''); render();};
  apply.onclick=async()=>{
    if (busy || !confirm('Write these settings to '+base.serial+' and verify the readback?'+(plan.restart?' The inverter will restart and AC output may be interrupted.':''))) return;
    lock(true);
    back.disabled=apply.disabled=true;
    try {
      checkDevice(base);
      const credential=password.value; password.value='';
      const authorized=plan.protected ? authorizeFile(base,credential) : null;
      const target=buildDraft(base,draft,authorized);
      if (JSON.stringify(target.changes)!==JSON.stringify(plan.changes) || target.assistants)
        throw Error('The comparison changed. Read again before continuing.');
      const result=await client.apply(base,target,progress);
      checkDevice(result.file);
      base=result.file; draft={}; render();
      status('Settings verified by fresh readback.');
    } catch(e) {
      base=null; draft={}; panel.replaceChildren(); panel.hidden=true;
      status(e.message+' Read again to check the current values.',true);
    } finally {lock(false);window.scrollTo(0,0);}
  };
  window.scrollTo(0,0);
}
$('read').onclick=$('reread').onclick=read;
$('reset').onclick=()=>{if(!busy){draft={};status('');render();}};
$('preview').onclick=review;
