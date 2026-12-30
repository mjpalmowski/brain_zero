import { physical, patchRaw, parse, FLAGS, difference, assistantConfigurationChanged, checksum } from './rvsc.mjs';
import { REFERENCE } from './reference.mjs';
// The web editor never imports Assistant libraries or modifies Assistant programs.
// Apply the conservative ESS restrictions to any installed Assistant and
// keep unverified grid transitions (None / external protection) unavailable.
const externalProtection=code=>code===3 || code===4;
const protectionWarning='This standard requires external anti-islanding protection.';
const installedGridAssistant=()=>null;
const hasInstalledEss=file=>hasAssistants(file);
import { qualifiedSetting, internalInputLimit, allows60Hz } from './settings-editor-profiles.mjs';
import { profilesForFile, gridValidity, NEUTRAL_BYPASS_PROFILES } from './grid.mjs';
import {GRID_EDITOR_CONTROLS,exportControl,gridSelectionSupported,gridDefinition,gridDeviceSupported,gridControlSupported,gridControlState,gridControlLimits,gridUiValue,writeGridControl,gridControlGroup} from './grid-editor.mjs';
const scalar = (key,id,group,label,unit='',extra={}) => ({key,id,group,label,unit,...extra});
const flag = (key,id,bit,group,label,inverted=false,help='') => scalar(key,id,group,label,'',{bit:1<<bit,inverted,help});
export const FIELDS = [
 scalar('input_current',6,'general','AC input current limit','A',{help:'Stored limit. A remote controller can overrule it when the remote option is enabled.'}),
 flag('remote_input',1,14,'general','Allow remote AC input current limit'),
 flag('dynamic_limiter',1,12,'general','Dynamic current limiter',false,'Generator response compensation. ESS overrides this setting.'),
 flag('external_sensor',60,6,'general','External AC current sensor connected',false,'Select only with a compatible external sensor fitted. Switching to internal sensing restores the limit for this inverter.'),
 scalar('system_frequency',0,'general','System frequency','Hz',{bit:4,options:[{value:50,label:'50 Hz'},{value:60,label:'60 Hz'}],flagOptions:true,help:'Sets the inverter frequency. An active Virtual Switch keeps its own frequency setting. Your selected grid standard stays in place.'}),
 scalar('secondary_current',49,'general','AC input 2 current limit','A'),
 flag('remote_secondary',0,15,'general','Allow remote AC input 2 limit'),
 scalar('sensor_rating',89,'general','External sensor rating','A',{options:Array.from({length:10},(_,i)=>({value:i+1,label:`${(i+1)*100} A`}))}),
 flag('charger_enabled',0,6,'charger','Enable charger',true),
 scalar('charge_current',4,'charger','Maximum charge current','A',{help:'The stored DC current ceiling. ESS, voltage regulation and other limits may reduce actual current.'}),
 scalar('absorption_voltage',2,'charger','Absorption voltage','V',{help:'Use the absorption voltage specified for your battery.'}),
 scalar('float_voltage',3,'charger','Float voltage','V',{help:'Clamped down to absorption voltage when either voltage changes, matching VEConfigure.'}),
 scalar('charge_curve',10,'charger','Charge curve','',{options:[{value:1,label:'Fixed'},{value:2,label:'Adaptive'},{value:3,label:'Adaptive + BatterySafe'}],help:'Changing the curve resets repeated absorption, its interval and storage mode. Review includes these changes.'}),
 scalar('absorption_time',9,'charger','Maximum absorption time','h',{multiplier:1/60}),
 scalar('repeated_absorption',7,'charger','Repeated absorption time','h',{multiplier:1/60}),
 scalar('repeat_interval',8,'charger','Absorption repeat interval','days',{multiplier:1/1440}),
 flag('storage',0,11,'charger','Storage mode'),
 flag('bulk_protection',0,4,'charger','Stop after excessive bulk',true),
 flag('weak_ac',0,14,'charger','Weak AC input'),
 flag('lithium',60,4,'charger','Lithium battery profile'),
 flag('tubular_plate',1,13,'charger','Tubular plate traction curve',false,'Equalization curve for suitable lead-acid batteries. Check the equalization voltage for your battery before enabling it. Enabling lithium clears this flag.'),
 flag('vebus_bms',60,7,'charger','Configured for VE.Bus BMS',false,'Requires a VE.Bus BMS. An external SOC feed alone is not a VE.Bus BMS.'),
 scalar('temperature_compensation',87,'charger','Temperature compensation','mV/°C',{multiplier:-1000}),
 scalar('temperature_stop',86,'charger','Stop charging below battery temperature','°C',{nullable:true,help:'Disabled uses the native zero sentinel. A usable battery-temperature sensor is required.'}),
 flag('disable_vsense',60,8,'charger','Disable voltage sense',false,'Diagnostic setting; normally leave disabled.'),
 flag('renewable_priority',60,9,'charger','Prioritize other energy sources',false,'Native warning: do not use with ESS or off-grid systems. This switches the charger to float at the sustain voltage until the repeated absorption interval expires.'),
 scalar('priority_voltage',88,'charger','Sustain voltage','V'),
 scalar('output_voltage',5,'inverter','Inverter output voltage','V'),
 flag('power_assist',0,5,'inverter','PowerAssist',false,'ESS overrides PowerAssist. This is not an ESS charge/discharge power control.'),
 scalar('boost_factor',48,'inverter','Assist current boost factor','×',{help:'ESS overrides PowerAssist and its boost factor.'}),
 scalar('assist_current',73,'inverter','Maximum inverter current during assist','A'),
 flag('aes_enabled',0,8,'inverter','Enable AES',true),
 scalar('aes_type',1,'inverter','AES type','',{bit:32768,flagOptions:true,options:[{value:0,label:'Modified sine wave'},{value:1,label:'Search mode'}]}),
 scalar('aes_start',50,'inverter','Start AES below load','W',{nominalPower:true,help:'Uses factory nominal inverter voltage for current-to-power conversion, as VEConfigure does.'}),
 scalar('aes_hysteresis',51,'inverter','AES stop load above start','W',{nominalPower:true}),
 scalar('dc_shutdown',11,'inverter','DC low shutdown voltage','V',{help:'Ordinary inverter protection. ESS uses its own dynamic cutoff policy.'}),
 scalar('dc_restart',12,'inverter','DC low restart voltage','V',{relative:[11,1],help:'Absolute voltage encoded as a margin above shutdown. ESS overrides this ordinary threshold.'}),
 scalar('dc_prealarm',63,'inverter','DC low pre-alarm voltage','V',{relative:[12,1],help:'Absolute voltage encoded relative to restart. ESS overrides this ordinary threshold.'}),
 flag('ground_relay',0,13,'inverter','Ground relay enabled',true),
 flag('short_circuit_lock',82,0,'inverter','Do not restart after short-circuit',false,'Protected permanent flag. Valid embedded authorization is required before applying.'),
 scalar('soc_shutdown',83,'inverter','SOC shutdown','%',{help:'Set both SOC thresholds to zero to disable. ESS uses its own SOC policy.'}),
 scalar('soc_restart',84,'inverter','SOC restart','%',{help:'Must exceed SOC shutdown when enabled.'}),
 scalar('capacity',64,'battery','Battery capacity','Ah',{help:'Zero disables the internal monitor. Keep it enabled with ESS or battery-dependent assistants.'}),
 scalar('bulk_soc',65,'battery','State of charge when bulk finishes','%'),
 scalar('charge_efficiency',72,'battery','Charge efficiency','%',{multiplier:100}),
 flag('ups',0,3,'ac','UPS function',true),
 flag('wide_frequency',1,11,'ac','Accept wide input frequency (45–65 Hz)'),
 flag('inrush',0,7,'ac','Allow low voltage during inrush',true,'Requires UPS function to be disabled.'),
 scalar('ac_low_off',44,'ac','Low voltage disconnect','V'),
 scalar('ac_low_on',45,'ac','Low voltage reconnect','V',{relative:[44,1]}),
 scalar('ac_high_off',46,'ac','High voltage disconnect','V'),
 scalar('ac_high_on',47,'ac','High voltage reconnect','V',{relative:[46,-1]}),
 scalar('grid_code',81,'gridsettings','Grid profile','',{options:[],help:'Selecting a different profile restores all its standard grid limits. Review the change and restart warning before applying.'}),
 scalar('grid_pf_start',142,'gridsettings','Start P(f) frequency','Hz',{gridScale:0.00116415321826935,viewMin:50.1994509249926,viewMax:52.0003959536553}),
 scalar('grid_pf_delay',144,'gridsettings','P(f) start delay','s',{gridScale:0.0262144,viewMin:0.0786432,viewMax:1.9922944}),
 scalar('grid_pf_droop',143,'gridsettings','P(f) droop','%',{gridScale:0.0023283064365387,viewMin:2.00001522898674,viewMax:12.0000913739205}),
 {...flag('grid_aux_feed_disable',148,2,'gridsettings','Use AUX1 as disable feed-in signal',true),help:'If AUX1 is available. The grid word and both validity words are reviewed together.'},
];

// VS controls share a compatibility boundary: assistants and Virtual Switch cannot compete.
const redundant = new Set(['vsInverterPeriodTimeSettingEdit']);
for (const c of REFERENCE.controls.filter(c=>c.section==='VirtualSwitchsheet')) {
 if(c.bindings.length!==1||redundant.has(c.control))continue;
 const b=c.bindings[0], f=scalar('vs_'+c.control,b.id,'virtual',c.label.split('|')[0].replace(/"%[012]:s"/g,'alarm').replace(/%[012]?:?s/g,'generator / AC input'),c.unit,{control:c.control,help:'Stored Virtual Switch configuration. Editable only when the assistant area is empty.'});
 if(b.kind==='flag'){f.bit=b.mask;f.inverted=c.inverted;}
 if(c.options){f.options=c.options.map((o,i)=>({value:o.values===null?i:Number(o.values),label:o.label.replace(/ \(exact text (is )?in program\)/g,'')}));if(f.bit)f.flagOptions=true;}
 if(c.events.OnScaleSet?.name==='AdaptScaleToSeconds')f.multiplier=60;
 if(c.events.OnScaleSet?.name==='ConvertIInvLimitToPowerLimit')f.nominalPower=true;
 if(c.view_metadata.Reciproke){f.reciprocal=c.view_metadata.Scale;f.unit='Hz';}
 if(REFERENCE.settings[b.id].metadata.offset===-1){f.nullable=true;f.help+=' Disabled uses the native zero sentinel.';}
 FIELDS.push(f);
}
FIELDS.push(scalar('vs_stop_condition',58,'virtual','Battery stop condition','',{stopCondition:true,options:[{value:0,label:'Bulk finished'},{value:1,label:'Absorption finished'},{value:2,label:'Battery voltage above threshold'}],help:'The native stop selector shares storage with its voltage threshold. Selecting voltage restores the firmware default threshold.'}));
const vsLabels={vs_vs2UBatOffEdit:'Battery stop voltage',vs_FilterTimeVS2UBatHighSettingEdit:'Battery stop-condition delay',vs_vsonTemperatureComboBox:'Temperature switch-on trigger',vs_vsonLowBatteryComboBox:'Low-battery switch-on trigger',vs_vsonOverloadComboBox:'Overload switch-on trigger',vs_vsonUBatRippleComboBox:'DC-ripple switch-on trigger',vs_vsoffTemperatureComboBox:'Temperature switch-off trigger',vs_vsoffLowBatteryComboBox:'Low-battery switch-off trigger',vs_vsoffOverloadComboBox:'Overload switch-off trigger',vs_vsoffUBatRippleComboBox:'DC-ripple switch-off trigger',vs_VSonTempLEDDelaySettingEdit:'Temperature switch-on delay',vs_VSonBatLEDDelaySettingEdit:'Low-battery switch-on delay',vs_VSonOverloadLEDDelaySettingEdit:'Overload switch-on delay',vs_VSonRippleLEDDelaySettingEdit:'DC-ripple switch-on delay',vs_VSoffTempLEDDelaySettingEdit:'Temperature switch-off delay',vs_VSoffBatLEDDelaySettingEdit:'Low-battery switch-off delay',vs_VSoffOveloadLEDDelaySettingEdit:'Overload switch-off delay',vs_VSoffRippleLEDDelaySettingEdit:'DC-ripple switch-off delay'};
for(const f of FIELDS)if(vsLabels[f.key])f.label=vsLabels[f.key];
FIELDS.find(f=>f.id===70).help+=' Zero disables the SOC start condition; the internal battery monitor must be enabled.';
const gridLabels={ReactivePowerTypeSettingComboBox:'Reactive power regulation',VDEReactivePowerFixedCosPhi:'Fixed power factor',VDEReactivePowerFixedQ:'Fixed reactive power',VDEReactivePowerFilterDelay:'Reactive power filter time',MinCosPhi:'Minimum power factor (0 disables)',PLockInSettingEdit:'Power lock-in',PLockOutSettingEdit:'Power lock-out',ULockInSettingEdit:'Voltage lock-in',UlockoutSettingEdit:'Voltage lock-out',EnableLockInOnUSettingCheckBox:'Use voltage lock-in/out'};
for(const c of GRID_EDITOR_CONTROLS){
 const alias=c.grid_family==='UKGridCodePage'&&FIELDS.find(f=>f.group==='gridsettings'&&f.key!=='grid_code'&&c.bindings.length===1&&f.id===c.bindings[0].id&&(f.bit||65535)===c.bindings[0].mask);
 if(alias){alias.gridControl=c.control;alias.gridAlias=true;alias.control=c.control;alias.gridGroup=alias.key==='grid_aux_feed_disable'?'inputs':'frequency';continue;}
 let label=(gridLabels[c.control]||c.label).split('|')[0].replaceAll('Â§','§').replace(/treshold/g,'threshold').replace(/nework|Nework/g,m=>m[0]==='N'?'Network':'network').replace(/apparant/g,'apparent').replace(/FeedIn/g,'feed-in');
 const powerPoints={SettingEdit37:1,SettingEdit35:2,SettingEdit38:3,SettingEdit40:4,SettingEdit54:1,SettingEdit56:2,SettingEdit58:3,SettingEdit60:4};
 if(powerPoints[c.control])label='Maximum power at V'+powerPoints[c.control];
 const direction=c.control.match(/^AS4777PUInvertChargeSettingComboBox([1-4])$/)||c.control.match(/^SettingComboBox([2-5])$/);
 if(direction)label='Direction at V'+(c.control.startsWith('SettingCombo')?Number(direction[1])-1:direction[1]);
 const point=c.control.match(/^VDEReactivePowerCurve(CosPhi|Q)(_X)?([1-4])$/);
 if(point)label=(point[2]?(point[1]==='Q'?'Voltage':'Power'):(point[1]==='Q'?'Reactive power':'Power factor'))+' at point '+point[3];
 label=label.charAt(0).toUpperCase()+label.slice(1);
 const f=scalar('grid_'+c.control,c.bindings[0].id,'gridsettings',label,c.unit,{gridControl:c.control,control:c.control,gridGroup:gridControlGroup(c.control)});
 if(['TSettingCheckBox','TCheckBox'].includes(c.type))f.bit=1;
 if(c.options)f.options=c.options.map((o,i)=>({value:Number(o.values??i),label:o.label}));
 FIELDS.push(f);
}
export const fieldUnit=(file,f)=>f.gridControl?gridDefinition(file,f.gridControl).unit:f.unit;
export function hasAssistants(file){
 return (file.unitInfo[8] >> 4) !== 15;
}
export function descriptorMatches(file,id){
 const s=file.settings[id],p=REFERENCE.settings[id];
 return Boolean(p&&s?.supported&&p.supported&&['scale','offset','default','min','max'].every(k=>s[k]===p.metadata[({min:'minimum',max:'maximum'})[k]||k]));
}
export function supported(file,f){
 if(f.key==='grid_code')return file.settings[81]?.supported && gridSelectionSupported(file);
 if(exportControl(f.gridControl))return gridControlSupported(file,f.gridControl);
 const reference=(file.firmware&0xffffff)===REFERENCE.firmware;
 const verified=reference?descriptorMatches(file,f.id):file.settings[f.id]?.supported&&qualifiedSetting(file,f.key);
 if(!verified)return false;
 if(f.group==='gridsettings'&&!gridDeviceSupported(file))return false;
 if(f.gridControl)return gridControlSupported(file,f.gridControl);
 if(f.group==='virtual'&&hasAssistants(file))return false;
 if(f.bit)return Boolean(file.settings[f.id].max&f.bit);
 return !f.relative||(reference?descriptorMatches(file,f.relative[0]):file.settings[f.relative[0]].supported);
}
// Runtime availability observed in real VEConfigure, independently of descriptor
// support. Hidden settings remain inspectable and are preserved during import.
export function fieldState(file,f){
 if(!supported(file,f))return{editable:false,reason:f.group==='virtual'&&hasAssistants(file)?'Locked while assistants are installed.':'Outside the audited device descriptors.'};
 if(f.gridControl)return gridControlState(file,f.gridControl);
 const key=f.key,lithium=Boolean(file.settings[60].raw&16),charger=!(file.settings[0].raw&64),grid=file.settings[81].raw;
 let reason='';
 if(key==='assist_current')reason='Not exposed by VEConfigure on this audited model; inspection and file preservation only.';
 else if((key==='priority_voltage'||(key==='renewable_priority'&&!(file.settings[60].raw&512)))&&hasInstalledEss(file))reason='Keep Prioritize other energy sources off while ESS is installed.';
 else if(key==='inrush')reason='Automatically follows the UPS setting on this audited model.';
 else if((f.group==='ac'||key==='ground_relay')&&grid>1)reason='The selected national grid profile controls this setting.';
 else if(f.group==='charger'&&!['charger_enabled','renewable_priority','priority_voltage','repeated_absorption','repeat_interval'].includes(key)&&!charger)reason='Enable the charger to edit its settings.';
 else if(['storage','tubular_plate','temperature_compensation'].includes(key)&&lithium)reason='Available with the lead-acid profile; disable the lithium flag first.';
 else if(['vebus_bms','temperature_stop'].includes(key)&&!lithium)reason='Available with the lithium battery profile.';
 else if(key==='boost_factor'&&!(file.settings[0].raw&32))reason='Enable PowerAssist to edit its boost factor.';
 else if(['aes_type','aes_start','aes_hysteresis'].includes(key)&&(file.settings[0].raw&256))reason='Enable AES to edit its mode and load thresholds.';
 else if(key==='priority_voltage'&&!(file.settings[60].raw&512))reason='Enable energy-source prioritization to edit its sustain voltage.';
 else if(['bulk_soc','charge_efficiency','soc_shutdown','soc_restart'].includes(key)&&file.settings[64].raw===0)reason='Enable the internal battery monitor first.';
 if(!reason&&f.group==='virtual'&&key!=='vs_VirtualSwitchActionSelectRadioGroup'){
  const mode=file.settings[15].raw,simple=[1,2,5,6].includes(mode),dedicated=[3,4,5,6].includes(mode),generator=[4,6].includes(mode),period=file.settings[60].raw&12;
  const secondary=[52,53,54,55,56,57,58,59,70].includes(f.id)||['vs_ClearVS2WhenAC1CheckBox','vs_InvertVS2RelayDriving'].includes(key);
  const frequencyOption=[62,66,67,68,69].includes(f.id)||key==='vs_ChangePeriodTimeOnUBatCheckBox';
  if(secondary&&!dedicated)reason='Select a dedicated generator or AC-input mode first.';
  else if(!secondary&&!simple&&!(frequencyOption&&mode>0))reason='Select a Virtual Switch mode with on/off conditions first.';
  else if(key==='vs_ClearVS2WhenAC1CheckBox'&&!file.settings[49].supported)reason='This single-input model has no AC input 2.';
  else if(key==='vs_InvertVS2RelayDriving'&&!generator)reason='Relay polarity applies to dedicated generator control.';
  else if(f.id===62&&!period)reason='Enable a frequency-change trigger first.';
  else if([66,67,68,69].includes(f.id)&&!(period&8))reason='Enable voltage-triggered frequency change first.';
  else if(f.id===66&&file.settings[67].raw===0||f.id===68&&file.settings[69].raw===0)reason='Enable the corresponding voltage-trigger delay first.';
  else if(f.id===52&&file.settings[53].raw===0||f.id===54&&file.settings[55].raw===0||f.id===56&&(file.settings[53].raw===0||file.settings[57].raw===0)||f.id===57&&file.settings[53].raw===0)reason='Enable the corresponding start/stop load or voltage delay first.';
  else if([58,59].includes(f.id)&&file.settings[55].raw===0&&file.settings[70].raw===0)reason='Enable a battery-voltage or SOC start condition first.';
  else if(key==='vs_vs2UBatOffEdit'&&file.settings[58].raw<=1)reason='Select the voltage-based battery stop condition first.';
  else if(f.id===70&&file.settings[64].raw===0)reason='Enable the internal battery monitor first.';
  else {
   const delayByKey={vs_vsonIInvHighEdit:19,vs_SettingEdit1:20,vs_SettingEdit2:21,vs_vsoffIInvLowEdit:31,vs_SettingEdit19:32,vs_SettingEdit18:33,vs_vsonTemperatureComboBox:24,vs_vsonLowBatteryComboBox:25,vs_vsonOverloadComboBox:26,vs_vsonUBatRippleComboBox:27,vs_vsoffTemperatureComboBox:39,vs_vsoffLowBatteryComboBox:40,vs_vsoffOverloadComboBox:41,vs_vsoffUBatRippleComboBox:42};
   const delay=delayByKey[key];if(delay&&file.settings[delay].raw===0)reason='Enable the corresponding condition delay first.';
  }
 }
 return{editable:!reason,reason};
}
export function gridProfileOptions(file){
 const installed=hasAssistants(file), assistant=installed?installedGridAssistant(file):null;
 return profilesForFile(file).map(p=>{
  let reason='';
  if(assistant==='ESS'&&p.code===0)reason='ESS requires a grid standard that allows DC feed-in. Choose the standard for this installation.';
  if(installed&&!assistant&&(p.code===0||externalProtection(p.code)))reason='This Assistant setup needs verification. Import its matching Assistant library or review the file in VEConfigure.';
  const acknowledgement=assistant==='ESS'&&externalProtection(p.code)&&!externalProtection(file.settings[81].raw);
  return{value:p.code,label:p.label,disabled:Boolean(reason),reason,acknowledgement};
 });
}
export function fieldOptions(file,f){
 if(f.key==='grid_code')return gridProfileOptions(file);
 if(f.gridControl)return gridDefinition(file,f.gridControl).options?.map((o,i)=>({value:Number(o.values??i),label:o.label}));
 return f.options?.map(o=>({...o,disabled:f.key==='charge_curve'&&o.value===3&&Boolean(file.settings[60].raw&16)||f.key==='system_frequency'&&o.value===60&&!allows60Hz(file)}));
}
// Preserve native callbacks across successive edits, including returning a
// selector to its original value after it has changed related stored settings.
export function editDraft(base,drafts,key,value,imported=null){
 const next={...drafts,[key]:value,$edits:[...(drafts.$edits||Object.entries(drafts).filter(([k])=>!k.startsWith('$')))],$pending:{...drafts.$pending}};
 try{
  const before=draftFile(base,drafts,imported),candidate=[...next.$edits,[key,value]],after=buildDraft(base,{$edits:candidate},imported,{skipValidation:true}).file;
  delete next.$pending[key];
  if(!sameConfigurationForDraft(before,after))next.$edits=candidate;
  if(!Object.keys(next.$pending).length&&sameConfigurationForDraft(after,imported||base))return{};
 }catch(error){next.$pending[key]=error.message;}
 return next;
}
export function draftFile(base,drafts={},imported=null){return buildDraft(base,drafts,imported,{skipValidation:true,ignorePending:true}).file;}
const sameConfigurationForDraft=(a,b)=>a.settings.every((s,i)=>s.raw===b.settings[i].raw)&&!assistantConfigurationChanged(a,b);
function remember(labels,id,f){
 if(!f)return;const old=labels.get(id);
 labels.set(id,old&&old.key!==f.key?{...f,label:old.label+' / '+f.label,rawDisplay:true}:old||f);
}
function finishPlan(base,target,labels){
 const plan=planFromFiles(base,target,labels);
 for(const c of plan.changes)if(labels.get(c.id)?.rawDisplay){c.raw=true;c.from=c.rawFrom;c.to=c.rawTo;}
 return plan;
}
const factor=(file,f)=>(f.multiplier??1)*(f.nominalPower?physical(file.settings[5],file.settings[5].default):1);
function baseValue(file,id){return physical(file.settings[id])+(id===12?physical(file.settings[11]):0);}
export function readValue(file,f,raw=file.settings[f.id].raw){
 if(f.gridControl){const id=gridDefinition(file,f.gridControl).bindings[0].id,view=arguments.length>2?{...file,settings:file.settings.map(s=>s.id===id?{...s,raw}:s)}:file;return gridUiValue(view,f.gridControl);}
 if(!file.settings[f.id].supported)return null;
 if(f.nullable&&raw===0)return null;
 if(f.stopCondition)return raw<=1?raw:2;
 if(f.bit){const set=Boolean(raw&f.bit);return f.flagOptions?f.options[set?1:0].value:f.inverted?!set:set;}
 if(f.reciprocal)return 1/(raw*f.reciprocal);
 if(f.gridScale)return raw*f.gridScale;
 const v=physical(file.settings[f.id],raw)*factor(file,f);
 return f.relative?baseValue(file,f.relative[0])+f.relative[1]*v:v;
}
export function limits(file,f){
 if(f.gridControl)return gridControlLimits(file,f.gridControl);
 const s=file.settings[f.id];if(!s.supported||f.bit)return{min:0,max:0,step:1};
 if(f.gridScale)return{min:f.viewMin,max:f.viewMax,step:f.gridScale};
 const a=readValue(file,{...f,nullable:false},f.nullable?Math.max(1,s.min):s.min),b=readValue(file,{...f,nullable:false},s.max);
 return{min:Math.min(a,b),max:f.key==='input_current'&&!(file.settings[60].raw&64)?Math.min(internalInputLimit(file),Math.max(a,b)):Math.max(a,b),step:f.reciprocal?'any':Math.abs((s.scale<0?1/-s.scale:s.scale||1)*factor(file,f))};
}
function number(value,label){const n=typeof value==='number'?value:typeof value==='string'&&value.trim()?Number(value):NaN;if(!Number.isFinite(n))throw Error(`${label} needs a finite numeric value.`);return n;}
function fieldRaw(file,f,value,proposed){
 const s=file.settings[f.id];
 if(f.stopCondition){const n=number(value,f.label);if(![0,1,2].includes(n))throw Error('Invalid battery stop condition.');return n<2?n:proposed>1?proposed:s.default;}
 if(f.bit){let set;if(f.flagOptions){const i=f.options.findIndex(o=>o.value===number(value,f.label));if(i<0)throw Error(`Invalid ${f.label}.`);set=i===1;}else{if(typeof value!=='boolean')throw Error(`${f.label} must be on or off.`);set=f.inverted?!value:value;}return set?proposed|f.bit:proposed&~f.bit;}
 if(value===null&&f.nullable)return 0;
 let n=number(value,f.label);if(f.options&&!fieldOptions(file,f).some(o=>o.value===n))throw Error(`Invalid ${f.label}.`);
 if(f.gridScale){if(n<f.viewMin-1e-9||n>f.viewMax+1e-9)throw Error(`${f.label} must be between ${display(f.viewMin)} and ${display(f.viewMax)} ${f.unit}.`);return Math.round(n/f.gridScale);}
 if(f.relative)n=(n-baseValue(file,f.relative[0]))/f.relative[1];n/=factor(file,f);
 const encoded=f.reciprocal?1/(n*f.reciprocal):s.scale<0?n*-s.scale-s.offset:n/(s.scale||1)-s.offset,raw=Math.round(encoded);
 if(!Number.isFinite(encoded)||raw<(f.nullable?Math.max(1,s.min):s.min)||raw>s.max||encoded<s.min-1e-6||encoded>s.max+1e-6){const l=limits(file,f);throw Error(`${f.label} must be between ${display(l.min)} and ${display(l.max)} ${f.unit}.`);}
 // Show quantized values in Review; retain strict precision for the first validated editors.
 if(['charge_current','absorption_voltage','float_voltage','boost_factor'].includes(f.key)&&Math.abs(encoded-raw)>1e-6)throw Error(`${f.label} does not support that step size.`);
 return raw;
}
export function accessFor(file,id,from,to){let a=file.settings[id].access;if(FLAGS.includes(id))for(let bit=0;bit<16;bit++)if((from^to)&(1<<bit))a|=file.flagAccess[FLAGS.indexOf(id)*16+bit];return a;}
export function compatibleImport(base,other){
 const d=difference(base,other);
 if(!base.versionA.every((v,i)=>v===other.versionA[i])||!base.versionB.every((v,i)=>v===other.versionB[i])||(base.unitInfo[8]&15)!==(other.unitInfo[8]&15)||(other.unitInfo[8]>>4)<14)throw Error('The imported firmware identity or unit index differs from the original.');
 if(d.schema||!base.unitId.every((v,i)=>v===other.unitId[i])||base.model!==other.model||base.assistants.length!==other.assistants.length||base.unitInfo.some((v,i)=>i!==8&&v!==other.unitInfo[i]))throw Error('The imported configuration has different device metadata, grid descriptors or assistant memory size.');
 for(const c of d.settings){const s=base.settings[c.id];if(!s.supported||(FLAGS.includes(c.id)?((c.from^c.to)&~s.max)!==0:c.to<s.min||c.to>s.max))throw Error(`Imported setting ${c.id} is unsupported or outside inverter bounds.`);if([13,14,76,77,78,79,80,85].includes(c.id))throw Error(`Imported setting ${c.id} changes topology or device identity, outside single-inverter configuration.`);}
 if ((base.unitInfo[8] >> 4) < 14) throw Error('The original Assistant presence flag is unknown.');
 if ((base.unitInfo[8] >> 4) === 15 && (other.unitInfo[8] >> 4) === 14 &&
     base.assistants.every((value, i) => value === other.assistants[i])) {
   const bank = other.assistants, end = bank.length;
   const directory = [6, 8, 10].every(offset => bank[end - offset] !== 255 || bank[end - offset + 1] !== 255);
   if (end < 64 || !directory || ((checksum(bank) + end / 4) >>> 0) !== 0)
     throw Error('Restoring Assistants requires a complete program with a valid directory and checksum.');
 }
 return d;
}
export function planFromFiles(base,target,labels=new Map()){
 const diff=compatibleImport(base,target),changes=diff.settings.map(c=>{const f=labels.get(c.id),a=accessFor(base,c.id,c.from,c.to);return{key:f?.key,id:c.id,label:f?.label||settingName(c.id),unit:f?.unit||'',from:f?readValue(base,f):c.from,to:f?readValue(target,f):c.to,rawFrom:c.from,rawTo:c.to,raw:!f,protected:Boolean(a&127),restart:Boolean(a&128)};});
 const effects=FIELDS.filter(f=>f.relative&&base.settings[f.id].raw===target.settings[f.id].raw&&readValue(base,f)!==readValue(target,f)).map(f=>({id:f.id,label:f.label,unit:f.unit,from:readValue(base,f),to:readValue(target,f)}));
 return{bytes:target.bytes,file:target,changes,effects,assistants:diff.assistants,restart:diff.assistants||changes.some(c=>c.restart),protected:changes.some(c=>c.protected),requiredAccess:changes.reduce((a,c)=>a|(accessFor(base,c.id,c.rawFrom,c.rawTo)&127),0)};
}
export function buildDraft(base,drafts={},imported=null,internal={}){
 if(!drafts||typeof drafts!=='object'||Array.isArray(drafts))throw Error('Invalid settings draft.');if(imported)compatibleImport(base,imported);
 const file=imported||base,changes=new Map(),labels=new Map();
 if(!internal.ignorePending&&drafts.$pending&&Object.keys(drafts.$pending).length)throw Error(Object.values(drafts.$pending)[0]);
 if(drafts.$edits){
  if(!Array.isArray(drafts.$edits)||drafts.$edits.length>4096)throw Error('Invalid edit history.');
  let working=file;const finalInputs={};let selectorTouched=false;
  let protectionReviewed=externalProtection(file.settings[81].raw);
  for(const action of drafts.$edits){
   if(!Array.isArray(action)||action.length!==2||typeof action[0]!=='string'||action[0].startsWith('$'))throw Error('Invalid edit action.');
   const [key,value]=action,plan=buildDraft(working,{[key]:value},null,{skipValidation:true,deferGridWrite:true,protectionReviewed});working=plan.file;finalInputs[key]=value;
   if(plan.changes.some(c=>c.id===81)){
     selectorTouched=true;
     if(externalProtection(working.settings[81].raw))protectionReviewed=true;
   }
   for(const c of plan.changes){const f=FIELDS.find(f=>f.key===c.key);remember(labels,c.id,f&&c.raw?{...f,label:c.label,rawDisplay:true}:f);}
  }
  const gridChanged=selectorTouched||Array.from({length:62},(_,i)=>i+129).some(id=>working.settings[id].raw!==file.settings[id].raw);
  if(gridChanged&&!internal.deferGridWrite){const p=profilesForFile(working).find(p=>p.code===working.settings[81].raw),[a,b]=gridValidity(p.code,p.checkBOffset,working.settings[128].raw,working.settings[191].raw);working=parse(patchRaw(working,new Map([[128,a],[191,b]])));}
  if(!internal.skipValidation)validateDraft(base,working,finalInputs);
  return finishPlan(base,working,labels);
 }
 // Threshold sources precede their dependent absolute-value editors, regardless of input order.
 const priority=k=>k==='grid_code'?-60:k==='charger_enabled'?(drafts[k]?-50:50):({lithium:-40,vs_VirtualSwitchActionSelectRadioGroup:-35,charge_curve:-30,power_assist:-30,aes_enabled:-30,renewable_priority:-30,external_sensor:-30,ups:-30,capacity:-20,absorption_voltage:-12,float_voltage:-11,vs_vsChangeInverterPeriodCheckBox:-25,vs_ChangePeriodTimeOnUBatCheckBox:-25,dc_shutdown:0,dc_restart:1,dc_prealarm:2,ac_low_off:0,ac_low_on:1,ac_high_off:0,ac_high_on:1})[k]??(FIELDS.find(f=>f.key===k)?.nullable?-10:0);
 const put=(id,raw,key)=>{changes.set(id,raw);if(key)remember(labels,id,FIELDS.find(f=>f.key===key));};
 for(const key of Object.keys(drafts).sort((a,b)=>priority(a)-priority(b))){
  if(key==='$pending')continue;
  const f=FIELDS.find(f=>f.key===key),effective=parse(patchRaw(file,changes));
  if(!f||((file.firmware&0xffffff)===REFERENCE.firmware&&!descriptorMatches(file,f.id))||!supported(effective,f))throw Error(`Editing ${f?.label||key} is not supported for this file.`);
  if(f.gridControl){
   const edits=writeGridControl(effective,f.gridControl,drafts[key]),different=[...edits].some(([id,raw])=>raw!==effective.settings[id].raw),state=fieldState(effective,f);
   if(different&&!state.editable)throw Error(`${f.label}: ${state.reason}`);
   for(const [id,raw] of edits){changes.set(id,raw);remember(labels,id,{...f,id});}
   continue;
  }
  const input=drafts[key];
  const value=key==='grid_code'&&input&&typeof input==='object'?input.code:input;
  const raw=fieldRaw(effective,f,value,effective.settings[f.id].raw),different=raw!==effective.settings[f.id].raw,state=fieldState(effective,f);
  if(different&&!state.editable)throw Error(`${f.label}: ${state.reason}`);
  const option=f.options&&fieldOptions(effective,f).find(o=>o.value===Number(value));
  if(different&&option?.acknowledgement&&!internal.protectionReviewed&&input?.externalProtectionAcknowledged!==true)throw Error(protectionWarning+' Acknowledge the ESS warning to select this standard.');
  if(different&&option?.disabled)throw Error(key==='system_frequency'?'Use 50 Hz with this grid profile. The editor supports 60 Hz on verified firmware and grid combinations.':option.reason||`${f.label}: this option is unavailable in the current configuration.`);
  changes.set(f.id,raw);remember(labels,f.id,f);
  if(different&&key==='grid_code'){
   const profile=profilesForFile(effective).find(p=>p.code===raw);
   for(let id=129;id<=190;id++)put(id,profile.defaults[id]??65535);
   // Native selection sets the relay according to the chosen neutral path,
   // retaining every other flag. This also restores it when leaving bypass.
   put(0,NEUTRAL_BYPASS_PROFILES.includes(raw)?effective.settings[0].raw|8192:effective.settings[0].raw&~8192,'ground_relay');
   // Native selection disables DC-to-grid capability for None and enables it
   // when selecting a grid standard, preserving the other charger flags.
   put(60,raw?effective.settings[60].raw|32:effective.settings[60].raw&~32);
  }
  if(different&&[2,3].includes(f.id)){
   const absorption=changes.get(2)??effective.settings[2].raw,float=changes.get(3)??effective.settings[3].raw;
   if(float>absorption)put(3,absorption,'float_voltage');
  }
  if(different&&key==='charge_curve'){
   put(7,raw===1?2:4,'repeated_absorption');put(8,raw===1?4:28,'repeat_interval');
   put(0,raw!==1&&!(effective.settings[60].raw&16)?(changes.get(0)??effective.settings[0].raw)|2048:(changes.get(0)??effective.settings[0].raw)&~2048,'storage');
  }
  if(different&&key==='lithium'&&(raw&16)){
   put(0,(changes.get(0)??effective.settings[0].raw)&~2048,'storage');
   if(effective.settings[1].max&8192)put(1,(changes.get(1)??effective.settings[1].raw)&~8192,'tubular_plate');
   if(effective.settings[10].raw===3)put(10,1,'charge_curve');
  }
  if(different&&key==='lithium'&&!(raw&16)){
   if(effective.settings[60].max&128)put(60,raw&~128,'vebus_bms');
   if(effective.settings[86].supported)put(86,0,'temperature_stop');
  }
  if(different&&key==='system_frequency'&&effective.settings[15].raw===0)
   put(62,Number(drafts[key])===60?41667:50000,'vs_PeriodToFrequencySettingEdit');
  if(different&&key==='ups')put(0,drafts[key]?(changes.get(0)|128):(changes.get(0)&~128),'inrush');
  if(different&&key==='vs_vsChangeInverterPeriodCheckBox'&&drafts[key])put(60,changes.get(60)&~8,'vs_ChangePeriodTimeOnUBatCheckBox');
  if(different&&key==='vs_ChangePeriodTimeOnUBatCheckBox'&&drafts[key])put(60,changes.get(60)&~4,'vs_vsChangeInverterPeriodCheckBox');
  // Native generator callbacks keep every enabled start condition paired with
  // a stop condition. Raw 1 is the zero-second delay, raw 0 means disabled.
  if(different&&[55,70].includes(f.id)&&raw>0&&effective.settings[59].raw===0)put(59,1,'vs_FilterTimeVS2UBatHighSettingEdit');
  if(different&&f.id===53&&raw>0&&effective.settings[57].raw===0)put(57,1,'vs_FilterTimeVs2LoadLowSettingEdit');
  if(different&&f.id===59&&raw===0){put(55,0,'vs_FilterTimeVS2UBatLowSettingEdit');put(70,0,'vs_vs2StartOnSOCSettingEdit');}
  if(different&&f.id===57&&raw===0)put(53,0,'vs_FilterTimeVS2LoadHighSettingEdit');
  if(different&&[55,70].includes(f.id)&&raw===0&&(f.id===55?effective.settings[70].raw:effective.settings[55].raw)===0)put(59,0,'vs_FilterTimeVS2UBatHighSettingEdit');
  if(different&&f.id===53&&raw===0)put(57,0,'vs_FilterTimeVs2LoadLowSettingEdit');
 }
 if(drafts.external_sensor===false&&changes.has(60)){
  const limit=internalInputLimit(file);
  if(physical(file.settings[6],changes.get(6)??file.settings[6].raw)>limit)put(6,fieldRaw(file,FIELDS.find(f=>f.key==='input_current'),limit,file.settings[6].raw),'input_current');
 }
 const gridChanged=[...changes].some(([id,raw])=>(id===81||id>=129&&id<=190)&&raw!==file.settings[id].raw);
 if(gridChanged){
   const profiles=profilesForFile(file),code=changes.get(81)??file.settings[81].raw,profile=profiles.find(p=>p.code===code);
   if(!profile)throw Error('The selected grid profile is not supported by this file.');
   const originalProfile=profiles.find(p=>p.code===file.settings[81].raw),oldA=file.settings[128].raw,oldB=file.settings[191].raw;
   const uncommissioned=file.firmware===2623498 && file.settings[81].raw===0 && code!==0 &&
     file.settings.slice(128,192).every(s=>s.raw===65535);
   if(!uncommissioned&&(!originalProfile||(oldA&255)!==file.settings[81].raw||(oldA&0xff00)!==(oldB&0xff00)||((oldB-oldA)&255)!==originalProfile.checkBOffset))throw Error('The opened grid validity words are inconsistent. Read a fresh configuration or use a validated VEConfigure export.');
   // Native selection preserves the generation byte; the file writer advances
   // it once, including when a compatible custom UK profile is reset.
   const initialA=code!==file.settings[81].raw?(file.settings[128].raw&0xff00)|code:file.settings[128].raw,initialB=code!==file.settings[81].raw?(file.settings[191].raw&0xff00)|((code+profile.checkBOffset)&255):file.settings[191].raw;
   const [a,b]=internal.deferGridWrite?[initialA,initialB]:gridValidity(code,profile.checkBOffset,initialA,initialB);changes.set(128,a);changes.set(191,b);
 }
 const target=parse(patchRaw(file,changes));
 if(!internal.skipValidation)validateDraft(base,target,drafts);
 return finishPlan(base,target,labels);
}
function validateDraft(file,target,drafts){
 const changed=id=>target.settings[id].raw!==file.settings[id].raw;
 if(hasInstalledEss(target)){
  if(target.settings[64].raw===0)throw Object.assign(Error('ESS requires the internal battery monitor. Enter your battery capacity in Ah on the Battery page.'),{page:'battery'});
  if((target.settings[60].raw&512)&&supported(target,FIELDS.find(f=>f.key==='renewable_priority')))
   throw Error('Turn off Prioritize other energy sources on the Charger page before saving or applying an ESS configuration.');
 }
 if(changed(6)&&!(target.settings[60].raw&64)&&physical(target.settings[6])>internalInputLimit(file))throw Error(`The internal-sensor configuration is limited to ${internalInputLimit(file)} A.`);
 if((changed(2)||changed(3))&&physical(target.settings[3])>physical(target.settings[2]))throw Error('Float voltage must not exceed absorption voltage.');
 if([11,12,63].some(changed)){const off=physical(target.settings[11]),on=baseValue(target,12),alarm=on+physical(target.settings[63]);if(off>=on||alarm<off||alarm>on)throw Error('DC thresholds require shutdown < restart and pre-alarm between shutdown and restart.');}
 if([44,45,46,47].some(changed)){const low=physical(target.settings[44]),high=physical(target.settings[46]);if(!(low<low+physical(target.settings[45])&&low+physical(target.settings[45])<high-physical(target.settings[47])&&high-physical(target.settings[47])<high))throw Error('AC reconnect thresholds must be inside disconnect thresholds, with no overlap.');}
 if((changed(83)||changed(84))&&!((target.settings[83].raw===0&&target.settings[84].raw===0)||(target.settings[83].raw>0&&target.settings[84].raw>target.settings[83].raw)))throw Error('SOC restart must exceed SOC shutdown; set both to zero to disable.');
 if(changed(64)&&target.settings[64].raw===0&&hasAssistants(target))throw Error('Keep the internal battery monitor enabled while assistants are installed.');
 if([64,70,83,84].some(changed)&&target.settings[64].raw===0&&[70,83,84].some(id=>target.settings[id].raw!==0))throw Error('SOC-dependent controls require the internal battery monitor.');
 if((changed(60)||changed(1))&&(target.settings[60].raw&16)&&(target.settings[1].raw&8192))throw Error('Lithium and tubular plate equalization profiles cannot both be enabled.');
 if(changed(0)&&!(target.settings[0].raw&8)&&!(target.settings[0].raw&128))throw Error('Allowing inrush voltage dips requires UPS function to be disabled.');
 if(changed(60)&&(target.settings[60].raw&12)===12)throw Error('Choose either Virtual Switch frequency shift or battery-voltage frequency shift, not both.');
 if(drafts.system_frequency!==undefined&&Number(drafts.system_frequency)!==50&&!allows60Hz(target))throw Error('Frequency changes with this grid profile have not been validated.');
}
export function authorizationProblem(plan,now=Math.floor(Date.now()/1000)){
 if(!plan.changes.length&&!plan.assistants)return'';const f=plan.file;
 if(plan.protected&&!f.credentialCount)return'Enter your grid password on the Grid profile page before applying protected changes.';
 if(f.credentialCount&&(f.settingsTime>now||now-f.settingsTime>86400||Math.abs(now-f.validTime)>86400))return'Authorization has expired. Read a fresh configuration from brain_zero, then enter the grid password again.';return'';
}
export function settingName(id){return REFERENCE.settings[id]?.symbol.replace(/^EPROM_/,'').replace(/([a-z])([A-Z])/g,'$1 $2')||`Setting ${id}`;}
export function display(value,unit=''){if(value===null)return'Disabled';return typeof value==='boolean'?value?'Enabled':'Disabled':typeof value==='number'?`${Number(value.toFixed(4))}${unit?' '+unit:''}`:String(value);}
