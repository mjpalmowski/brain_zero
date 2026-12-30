import {REFERENCE} from './reference.mjs';
import {GRID_RUNTIME_GROUPS,GRID_RUNTIME_INDEX,GRID_CONTROL_LAYOUT} from './grid-runtime.mjs';
import {GRID_PROFILE_CONTROLS,GRID_DESCRIPTOR} from './grid-scope.mjs';

import {settingsEditorProfile} from './settings-editor-profiles.mjs';
import {profilesForFile} from './grid.mjs';

export const exportControl = name => /^(MaxIInvSettingEdit(?:_[AB])?|MaxApparantPowerSettingEdit)$/.test(name);
export function gridSelectionSupported(file) {
  return gridDeviceSupported(file) || Boolean(settingsEditorProfile(file));
}

const byName=new Map(REFERENCE.controls.map(c=>[c.control,c]));
const reactive=name=>GRID_CONTROL_LAYOUT[name]?.path.includes('/VDEReactivePowerGroupBox/');
export const GRID_EDITOR_CONTROLS=REFERENCE.controls.filter(c=>GRID_PROFILE_CONTROLS.some(names=>names.includes(c.control))||reactive(c.control));
export function gridDeviceSupported(file){
 return(file.firmware&0xffffff)===REFERENCE.firmware&&file.model===47&&file.grid.length===GRID_DESCRIPTOR.length&&file.grid.every((v,i)=>v===GRID_DESCRIPTOR[i])&&file.settings.every((s,i)=>['scale','offset','default','min','max'].every(k=>s[k]===REFERENCE.settings[i].metadata[({min:'minimum',max:'maximum'})[k]||k]));
}
export function gridControlVisible(file,name){
 const c=gridDefinition(file,name);if(!c)return false;
 const names=GRID_PROFILE_CONTROLS[file.settings[81].raw]||[],path=GRID_CONTROL_LAYOUT[c.control]?.path||'';
 if(!reactive(c.control))return names.includes(c.control);
 if(!names.includes('ReactivePowerTypeSettingComboBox'))return false;
 const mode=readGridControl(file,'ReactivePowerTypeSettingComboBox'),newFormat=GRID_RUNTIME_INDEX[file.settings[81].raw]===2;
 if(path.includes('/VDECosPhiFixedSettings/'))return mode===0;
 if(path.includes('/VDECosPhiCurveSettings/'))return mode===1;
 if(path.includes('/VDEQFixedSettings/'))return mode===2;
 if(path.includes('/VDEQCurveSettings/'))return mode===3;
 if(path.includes('/ReactivePowerLimitationGroupBoxForCosSetpoint/'))return newFormat&&mode<2;
 if(path.includes('/ReactivePowerLimitationGroupBoxForQSetpoint/'))return newFormat&&mode>=2;
 return names.includes(c.control);
}
export function gridControlSupported(file,name){
 const c=gridDefinition(file,name),names=GRID_PROFILE_CONTROLS[file.settings[81].raw]||[];
 if(c && exportControl(c.control)){
  if(!names.includes(c.control) || !gridSelectionSupported(file) || !file.settings[169]?.supported)return false;
  const word=profilesForFile(file).find(p=>p.code===file.settings[81].raw)?.defaults[169];
  const shift=c.control.startsWith('MaxIInv')?0:8;
  return word!==undefined && ((word>>>shift)&255)!==255;
 }
 return Boolean(c&&gridDeviceSupported(file)&&(names.includes(c.control)||reactive(c.control)&&names.includes('ReactivePowerTypeSettingComboBox'))&&c.bindings.length&&c.bindings.every(b=>file.settings[b.id]?.supported));
}
export function gridControlState(file,name){
 const c=gridDefinition(file,name);let reason='';
 if(!gridControlSupported(file,c))reason='This setting is outside the validated hardware and grid profile.';
 else if(!gridControlVisible(file,c))reason='Select the corresponding response mode first.';
 else if(['ULockInSettingEdit','UlockoutSettingEdit'].includes(c.control)&&!readGridControl(file,'EnableLockInOnUSettingCheckBox'))reason='Enable voltage lock-in/out first.';
 else if(GRID_CONTROL_LAYOUT[c.control]?.path.includes('/EU_PU_Panel/')&&readGridControl(file,'EU_PUTypeComboBox')===0)reason='Enable the P(U) response first.';
 else if(['ChilePUStartSettingEdit','ChilePUStopSettingEdit'].includes(c.control)&&readGridControl(file,'ChilePUFunctionSettingComboBox')===0)reason='Enable the P(U) response first.';
 else if(['RomaniaPUStartSettingEdit','RomaniaPUStopSettingEdit'].includes(c.control)&&readGridControl(file,'RomaniaPUFunctionSettingComboBox')===0)reason='Enable the P(U) response first.';
 else if(['PolandFStart','PolandDroopSettingEdit'].includes(c.control)&&!readGridControl(file,'PolandEnableLFSMOCheckbox'))reason='Enable LFSM-O first.';
 else if(c.type==='TSettingEdit'&&gridControlLimits(file,c).min===gridControlLimits(file,c).max)reason='Fixed by the selected profile.';
 return{editable:!reason,reason};
}
export function gridControlGroup(name){
 if(reactive(name))return'reactive';
 const path=GRID_CONTROL_LAYOUT[name]?.path||'',label=byName.get(name)?.label||'';
 if(/AUX|DRM0/i.test(label)||/Aux|AUX/.test(name))return'inputs';
 if(/connect|ramp/i.test(label))return'connection';
 if(/P\(f[<>]?\)|network service|nework service|NS stop|Droop for|[PH][SC]Max/.test(label)||name.startsWith('CEI_'))return'frequency';
 if(/stage [12]|protection|trip delay/i.test(label))return'protection';
 if(/PU|NewAS4777Voltage|AS4777PUInvert|ASNZS_M|SettingEdit(27|34|35|37|38|40|54|56|58|60|61)$|SettingComboBox[2-5]$/.test(name))return'voltwatt';
 if(/Connect|Reconnect|PowerRamp/.test(name))return'connection';
 if(/PF|Poland|CEI_|SettingEdit(13|17|23|26|41|42)$|SettingCheckBox(3|4|5|6|7)$/.test(name))return'frequency';
 if(path.includes('/RomaniaGridCodePage/')||/Stage|Avg|UMains/.test(name))return'protection';
 return'limits';
}
export function gridWarnings(file){
 const messages=[];
 if(gridControlVisible(file,'EU_PFHighFStartSettingEdit')&&readGridControl(file,'EU_PFHighFStartSettingEdit')!==readGridControl(file,'EU_PFHighFStopSettingEdit'))messages.push('With different start and stop frequencies, the power limit holds its lowest reached value until the stop threshold is met.');
 if([9,18,19].includes(file.settings[81].raw)&&messages.length)messages.push('This grid standard normally uses equal start and stop frequencies. Confirm any deviation with the specified installation requirements.');
 return messages;
}
export const gridRound=value=>{
 const low=Math.floor(value),part=value-low;
 const rounded=Math.abs(part-.5)<=Number.EPSILON*Math.max(1,Math.abs(value))*2?low+(Math.abs(low)%2):Math.round(value);
 return rounded===0?0:rounded;
};
export function gridDefinition(file,name){
 const source=typeof name==='string'?byName.get(name):name;
 if(!source)return null;
 const override=GRID_RUNTIME_GROUPS[GRID_RUNTIME_INDEX[file.settings[81].raw]]?.find(c=>c.control===source.control);
 return {...source,bindings:override?.bindings||source.bindings,view_metadata:{...source.view_metadata,...override?.metadata},unit:override?.unit||source.unit,sequence:GRID_CONTROL_LAYOUT[source.control]?.sequence||[]};
}
const shift=mask=>{let n=0;while(n<16&&!(mask&(1<<n)))n++;return n;};
const signed=(n,bit)=>bit>0&&(n&(2**bit))?n-2**(bit+1):n;
const quantize=(value,c)=>{const places=c.view_metadata.ShowType?.match(/Prec(\d+)/)?.[1];return places===undefined?value:gridRound(value*10**Number(places))/10**Number(places);};
const ceiFrequency=(raw,scale=.05)=>gridRound((2500000/Math.max(1,raw))/scale)*scale;
export function ceiCoefficients(start,end){
 if(!Number.isFinite(start)||!Number.isFinite(end)||start<=0||end<=start)throw Error('Invalid CEI response interval.');
 const slope=-65536/(end-start),intercept=-slope*end,startTick=2500000/start,endTick=2500000/end,half=(startTick-endTick)/2,middle=endTick+half;
 const power=tick=>slope*2500000/tick+intercept,midPower=power(middle);
 function segment(span,reference,y0,y1){
  const m=Math.trunc((y1-y0)/span*256+.5)/256,b=y1-m*reference,pivot=reference-span/2;
  const errors=[Math.trunc(m*pivot)+b-power(pivot),Math.trunc(m*reference)+b-y1,Math.trunc(m*(reference-span))+b-y0];
  const correction=(Math.min(...errors)+Math.max(...errors))/2;
  return[gridRound(m*256),gridRound((gridRound(reference)-gridRound(span))*m+b-correction)];
 }
 for(let i=1;i<=4096;i++){
  const span=half+(i%2?1:-1)*Math.floor(i/2),first=segment(span,startTick,midPower,65536),second=segment(span,middle,0,midPower),words=[gridRound(span),...first,...second];
  if(words.every(v=>v>=0&&v<=65535))return words;
 }
 throw Error('The CEI response could not be encoded within its limits.');
}
function rawValue(file,c){
 const words=id=>file.settings[id].raw,b=c.bindings[0],handler=c.events.OnPeerDataSet?.name;
 if(!b)return null;
 if(handler==='UMainsMovingAveragePeerDataSet')return words(c.bindings[0].id)+65536*words(c.bindings[1].id);
 if(handler==='NewUMainsMovingAveragePeerDataSet')return signed(((words(c.bindings[0].id)>>12)&15)|((words(c.bindings[1].id)>>8)&240),7);
 if(['EU_FLowStage1DelaySettingEditPeerDataSet','EU_FHighStage1DelaySettingEditPeerDataSet'].includes(handler))return((words(c.bindings[0].id)&0xf000)>>4)|((words(c.bindings[1].id)&c.bindings[1].mask)>>>shift(c.bindings[1].mask));
 if(handler==='EU_WaitingTimeSettingEditPeerDataSet')return(words(b.id)&4095)-4096;
 if(handler==='PolandFStartPeerDataSet')return(words(b.id)>>8)&255;
 if(handler==='TOR_D4_DisconnectDelayPeerDataSet')return words(b.id)===3?0:gridRound((words(b.id)+15)*.0262144*2);
 return signed((words(b.id)&b.mask)>>>shift(b.mask),c.view_metadata.SignBit);
}
export function readGridControl(file,name){
 const c=gridDefinition(file,name);if(!c)return null;
 if(c.control==='PolandEnableLFSMOCheckbox')return file.settings[142].raw!==65535;
 const raw=rawValue(file,c),m=c.view_metadata,handler=c.events.OnPeerDataSet?.name;
 if(raw===null)return null;
 if(c.type==='TSettingCheckBox')return c.inverted?!raw:Boolean(raw);
 if(/^CEI_NS[HL]F(Start|Stop)FreqSettingEditPeerDataSet$/.test(handler||''))return ceiFrequency(file.settings[c.bindings[0].id].raw,m.Scale);
 if(handler==='CEI_NSStartStopDelaySettingEditPeerDataSet')return gridRound(((raw-2)*.0262144)/m.Scale)*m.Scale;
 if(['CEI_PCMaxDroopSettingEditPeerDataSet','CEI_PSMaxDroopSettingEditPeerDataSet'].includes(handler)){
  const high=handler.startsWith('CEI_PC'),id=high?129:135,start=2500000/file.settings[id].raw,end=1/(1/start+(high?-1:1)*file.settings[id+1].raw*8e-7);
  return gridRound((high?end-start:start-end)*200)/100;
 }
 if(handler==='PolandFStartPeerDataSet'&&file.settings[142].raw===65535)return null;
 if(handler==='VDECosPhiValuePeerDataSet'){const n=raw/32768;return gridRound((n>=1?2-n:-n)*100)/100;}
 if(handler==='MinCosPhiPeerDataSet')return raw&32768?0:gridRound(Math.cos(Math.atan(raw/256))*100)/100;
 if(handler==='NRS097PowerRampPeeringEditPeerDataSet')return gridRound(4000*32768*.0262144/(Math.max(1,raw)*1.05));
 if(m.Scale===undefined||c.bindings.length>1&&!['UMainsMovingAveragePeerDataSet','NewUMainsMovingAveragePeerDataSet','EU_FLowStage1DelaySettingEditPeerDataSet','EU_FHighStage1DelaySettingEditPeerDataSet'].includes(handler))return null;
 let value=(raw+(m.Offset??0))*m.Scale;if(m.Reciproke)value=1/value;
 return Number.isFinite(value)?value:null;
}
export function gridControlLimits(file,name){
 const c=gridDefinition(file,name),m=c.view_metadata;
 const places=m.ShowType?.match(/Prec(\d+)/)?.[1];
 return{min:quantize(m.Minimum??0,c),max:quantize(m.Maximum??65535,c),step:exportControl(c.control)?m.Scale:places===undefined?'any':10**-Number(places)};
}
export function gridUiValue(file,name){const c=gridDefinition(file,name),value=readGridControl(file,c);return typeof value==='number'&&c.type==='TSettingEdit'?quantize(value,c):value;}
export function minimumCosPhi(code,tag){return code===2||code>=17&&code<=20||code>=30&&code<=32||[11,12].includes(code)&&tag>=1||code===9&&tag>=2?.8:.9;}
const viewWith=(file,changes)=>({...file,settings:file.settings.map(s=>changes.has(s.id)?{...s,raw:changes.get(s.id)}:s)});
export function writeGridControl(file,name,value,{reset=false}={}){
 const c=gridDefinition(file,name);if(!c)throw Error('Unknown grid control.');
 const changes=new Map(),get=id=>changes.get(id)??file.settings[id].raw;
 const put=(b,n)=>changes.set(b.id,(get(b.id)&~b.mask)|((n<<shift(b.mask))&b.mask));
 if(c.control==='PolandEnableLFSMOCheckbox'){
  if(typeof value!=='boolean')throw Error('LFSM-O must be on or off.');
  if(value===readGridControl(file,c))return changes;
  changes.set(142,value?0x0808:65535);if(value)changes.set(144,(get(144)&0xff00)|100);return changes;
 }
 const m=c.view_metadata,handler=c.events.OnPeerDataSet?.name,b=c.bindings[0];let n;
 if(c.type==='TSettingCheckBox'){
  if(typeof value!=='boolean')throw Error(`${c.label} must be on or off.`);n=Number(c.inverted?!value:value);
 }else{
  if(typeof value==='string'&&!value.trim()||!Number.isFinite(Number(value)))throw Error(`${c.label} needs a finite numeric value.`);
  value=c.type==='TSettingEdit'?quantize(Number(value),c):Number(value);const bounds=gridControlLimits(file,c);
  if(value<bounds.min-1e-9||value>bounds.max+1e-9)throw Error(`${c.label} must be between ${bounds.min} and ${bounds.max} ${c.unit}.`);
  if(c.options&&!c.options.some((o,i)=>Number(o.values??i)===value))throw Error(`Invalid ${c.label}.`);
  n=gridRound((m.Reciproke?1/value:value)/m.Scale-(m.Offset??0));
 }
 if(/^CEI_NS[HL]F(Start|Stop)FreqSettingEditPeerDataSet$/.test(handler||'')){
  const frequency=n*m.Scale;put(b,gridRound(2500000/frequency));
  if(handler.includes('Start')){
   const high=handler.includes('HF'),droop=readGridControl(file,high?'CEI_PCMaxDroopSettingEdit':'CEI_PSMaxDroopSettingEdit'),words=high?ceiCoefficients(frequency,frequency+droop*.5):ceiCoefficients(frequency-droop*.5,frequency),at=high?130:136;
   words.forEach((raw,i)=>changes.set(at+i,raw));
  }
 }else if(['CEI_PCMaxDroopSettingEditPeerDataSet','CEI_PSMaxDroopSettingEditPeerDataSet'].includes(handler)){
  const high=handler.startsWith('CEI_PC'),frequency=readGridControl(file,high?'CEI_NSHFStartFreqSettingEdit':'CEI_NSLFStartFreqSettingEdit'),droop=n*m.Scale,words=high?ceiCoefficients(frequency,frequency+droop*.5):ceiCoefficients(frequency-droop*.5,frequency),at=high?130:136;
  words.forEach((raw,i)=>changes.set(at+i,raw));
 }else if(handler==='CEI_NSStartStopDelaySettingEditPeerDataSet')put(b,gridRound(n*m.Scale/.0262144)+2);
 else if(handler==='VDECosPhiValuePeerDataSet'){
  let cos=gridRound(value*100)/100;
  const minimum=minimumCosPhi(file.settings[81].raw,(file.settings[191].raw-file.settings[128].raw)&255);
  cos=cos<=-1?1:cos<0?Math.min(-minimum,cos):Math.max(minimum,Math.min(1,cos));
  put(b,gridRound((cos>0?2-cos:-cos)*32768));
 }else if(handler==='MinCosPhiPeerDataSet')put(b,value===0?65535:gridRound(Math.tan(Math.acos(gridRound(value*100)/100))*256));
 else if(handler==='NRS097PowerRampPeeringEditPeerDataSet')put(b,gridRound(4000*32768*.0262144/(gridRound(value)*1.05)));
 else if(handler==='TOR_D4_DisconnectDelayPeerDataSet')put(b,n===0?3:gridRound(Math.max(4,n*.5/.0262144-15)));
 else if(handler==='UMainsMovingAveragePeerDataSet'){put(c.bindings[0],n&65535);put(c.bindings[1],Math.floor(n/65536));}
 else if(handler==='NewUMainsMovingAveragePeerDataSet'){put(c.bindings[0],n&15);put(c.bindings[1],(n>>4)&15);}
 else if(['EU_FLowStage1DelaySettingEditPeerDataSet','EU_FHighStage1DelaySettingEditPeerDataSet'].includes(handler)){put(c.bindings[0],(n>>8)&15);put(c.bindings[1],n&255);}
 else if(handler==='PolandFStartPeerDataSet')put(b,((n&255)<<8)|(n&255));
 else put(b,n);
 if(handler==='EnableLockInOnUSettingCheckBoxPeerDataSet'){
  for(const [name,next] of [['ULockInSettingEdit',value?105:100],['UlockoutSettingEdit',100]])for(const [id,raw] of writeGridControl(viewWith(file,changes),name,next,{reset:true}))changes.set(id,raw);
 }
 if(c.control==='ReactivePowerTypeSettingComboBox'&&value!==readGridControl(file,c)){
  // Newer profiles reuse the same words for power and voltage lock-in. Native
  // mode changes clear both interpretations and disable the minimum-cos limit.
  if(GRID_RUNTIME_INDEX[file.settings[81].raw]===2&&(value<2)!==(readGridControl(file,c)<2)){changes.set(156,65535);changes.set(157,0);}
  if(GRID_RUNTIME_INDEX[file.settings[81].raw]===2&&value>=2)changes.set(148,get(148)|32);
  const target=viewWith(file,changes),definitions=[];
  if(value===0)definitions.push(['VDEReactivePowerFixedCosPhi',1]);
  if(value===1)for(let i=1;i<=4;i++)definitions.push([`VDEReactivePowerCurveCosPhi_X${i}`,[20,30,50,100][i-1]],[`VDEReactivePowerCurveCosPhi${i}`,i===4?-.95:1]);
  if(value===2)definitions.push(['VDEReactivePowerFixedQ',0]);
  if(value===3){
   const as=[6,7,15,16].includes(file.settings[81].raw),volts=as?[207,220,244,255]:[93,97,103,107],q=as?30:43.6;
   for(let i=1;i<=4;i++)definitions.push([`VDEReactivePowerCurveQ_X${i}`,volts[i-1]],[`VDEReactivePowerCurveQ${i}`,i===1?q:i===4?-q:0]);
  }
  for(const [name,next] of definitions)for(const [id,raw] of writeGridControl(viewWith(target,changes),name,next,{reset:true}))changes.set(id,raw);
 }
 if(!reset&&c.sequence.length){
  const after=viewWith(file,changes),values=c.sequence.map(name=>readGridControl(after,name)),equal=handler!=='GenericSequenceNoEqualsTest';
  for(let i=1;i<values.length;i++)if(values[i]!==null&&values[i-1]!==null&&(equal?values[i]<values[i-1]-1e-9:values[i]<=values[i-1]+1e-9))throw Error('Keep the curve points and protection thresholds in their displayed order.');
 }
 if(!reset&&c.control.startsWith('CEI_')){
  const next=viewWith(file,changes),low=readGridControl(next,'CEI_NSLFStartFreqSettingEdit'),lowStop=readGridControl(next,'CEI_NSLFStopFreqSettingEdit'),highStop=readGridControl(next,'CEI_NSHFStopFreqSettingEdit'),high=readGridControl(next,'CEI_NSHFStartFreqSettingEdit');
  if(low>lowStop||lowStop>50||highStop<50||highStop>high)throw Error('Keep the low-frequency start ≤ stop ≤ 50 Hz ≤ high-frequency stop ≤ start.');
 }
 return changes;
}
