R"HTML(<template id="inverter-template">
<header><h1>Inverter controls</h1></header>
<main><p id="availability" class="muted" role="status">Connecting…</p>
<section id="grid-support" aria-labelledby="grid-title"><h2 id="grid-title">Grid Support</h2>
<p id="support-ess-note" class="muted" hidden>Grid Support needs the ESS Assistant. You can save these settings for later. <a href="/multi">Inverter setup</a></p>
<form id="support-form" novalidate><fieldset id="support-fields" disabled>
<div class="row"><label for="grid-target">Target grid power</label><input id="grid-target" name="grid_setpoint" type="number" step="1" required aria-describedby="target-help"> W</div>
<p id="target-help" class="muted">+ imports from the grid, − exports, as in Venus.</p>
<div class="row"><label for="support-power">Maximum battery support</label><input id="support-power" name="max_discharge" type="number" min="0" step="1" placeholder="—" aria-describedby="support-help"> W <small id="support-range" class="muted"></small></div>
<p id="support-help" class="muted">While connected to the grid, this limits the AC power supplied by the battery. The grid supplies the rest. Enter 0 to stop discharge or leave blank for no user limit.</p>
<div class="row"><label for="support-reserve">Battery reserve (minimum SOC)</label><input id="support-reserve" name="min_soc" type="number" min="0" max="100" step="0.1" required> %</div>
<p id="reserve-help" class="muted"></p>
<details><summary>Limit grid import</summary><div class="row"><label for="support-import">Grid import limit</label><input id="support-import" name="max_import" type="number" min="0" step="1" placeholder="—" aria-describedby="import-help"> W</div>
<p id="import-help" class="muted">Leave blank for no user limit.</p>
<label for="support-peak">Peak shaving</label> <select id="support-peak" name="always_peak_shave"><option value="0">above the minimum SOC only</option><option value="1">always</option></select>
<p class="muted">Peak shaving: the battery covers what the house draws over the limit, and charging from the grid stays under it.</p></details>
<button type="submit" disabled>Save</button></fieldset><p id="support-status" role="status" hidden></p></form>
<p id="low-heat-message" role="alert" hidden></p><button id="reset-heat" type="button" hidden>Restore support after inspection</button></section>
<section><h2>Operating controls</h2>
<form id="mode-form"><div class="row"><label for="inverter-mode">Operating mode<br><output id="reported-mode">Unknown</output></label><select id="inverter-mode"><option value="On">On</option><option value="Charger only">Charger only</option><option value="Inverter only">Inverter only</option><option value="Off">Off</option></select><button id="mode-send">Apply mode</button></div></form>
<form id="current-form"><div class="row"><label for="current">AC input current limit<br><output id="reported-current">Unknown</output></label><input id="current" type="number" min="0" step="0.1" required><span>A</span><button id="current-send">Apply limit</button></div><p id="range" class="muted"></p></form>
<p class="aux-reading"><span id="aux-name">AUX relay</span> · <output id="aux-relay">Unknown</output></p>
<details class="aux-info"><summary aria-labelledby="aux-name aux-info-label"><span id="aux-info-label">Info</span></summary>
<div class="contact-guide"><p>This dry contact can signal a general alarm or low DC voltage, or start and stop a generator, depending on the inverter configuration.</p>
<p>COM is the common terminal. NO means normally open and NC means normally closed.</p>
<table><thead><tr><th scope="col">AUX relay</th><th scope="col"><bdi>COM–NO</bdi></th><th scope="col"><bdi>COM–NC</bdi></th></tr></thead>
<tbody><tr><th scope="row">Energised</th><td>Closed</td><td>Open</td></tr>
<tr><th scope="row">De-energised</th><td>Open</td><td>Closed</td></tr></tbody></table></div></details>
<p id="feedback" role="status" aria-live="polite" hidden></p></section>
<section><details id="ac-panel"><summary>Temporary battery power <small id="ac-status" class="muted" role="status">Waiting for grid readback</small></summary>
<p id="ac-help" aria-live="polite"></p>
<button id="ac-ignore" type="button" aria-describedby="ac-help" hidden>Use battery now</button>
<button id="ac-reconnect" type="button" aria-describedby="ac-help" hidden>Return to grid</button>
<details id="ac-limits" hidden><summary>Automatic return to grid</summary>
<form id="ac-settings"><p class="muted">Return to the grid when any limit below is reached. Saving limits does not start a session.</p>
<div class="row"><label>Battery charge (%)<input id="ac-soc" type="number" min="0" max="95" step="1" required></label><label>Battery voltage (V)<input id="ac-voltage" type="number" step="0.1" required></label><label>Maximum duration (min)<input id="ac-minutes" type="number" min="1" max="240" step="1" required></label></div>
<button id="ac-save" hidden>Save</button></form></details><p id="ac-feedback" role="status" hidden></p></details></section>
<section id="assist-section" hidden><details id="assist-panel"><summary>PowerAssist settings</summary><p class="muted">Stored inverter settings. Reads are explicit; saving changes only the supported PowerAssist flag or boost factor and checks inverter readback.</p>
<form id="assist-form"><div class="row"><label><input id="power-assist" type="checkbox" style="width:18px" disabled>PowerAssist enabled<br><output id="assist-enabled-read">Unknown</output></label></div>
<div class="row"><label for="assist-boost">Assist current boost factor<br><output id="assist-boost-read">Unknown</output></label><input id="assist-boost" type="number" step="0.0625" disabled required></div>
<div class="row"><button id="assist-save" disabled>Save PowerAssist settings</button><button id="assist-read" type="button">Read from inverter</button></div></form><p id="assist-feedback" role="status" aria-live="polite">Read the settings to edit them.</p></details></section>
<section id="pv-section" hidden><details id="pv-panel"><summary>Temporarily disable AC PV <small id="pv-status" class="muted" role="status">Waiting for readback…</small></summary><p class="muted">Confirmed Ignore AC operation only. Raises the AC output frequency, affecting every connected appliance. Restores automatically on timeout, reconnection, charging or a protection event. Readback confirms the inverter flag; solar restart may take longer.</p><p id="pv-blocked" class="muted" hidden></p><div class="row"><button id="pv-disable" hidden disabled>Disable AC PV</button><button id="pv-restore" hidden disabled>Restore PV now</button></div><form id="pv-settings"><div class="row"><label>Restore after (seconds)<input id="pv-seconds" type="number" min="10" max="300" step="1" required></label><button id="pv-save" disabled>Save duration</button></div></form><p id="pv-feedback" role="status"></p></details></section>
<section><details><summary>VE.Bus maintenance</summary><div class="row"><button id="redetect_vebus" type="button">Redetect VE.Bus system</button><button id="restart_vebus" type="button">Restart VE.Bus system</button><button id="restart-controller" type="button">Restart brain_zero controller</button></div><p class="muted">Restarting VE.Bus interrupts the inverter's AC output. Restarting brain_zero briefly pauses local control. Redetection runs device discovery again.</p><p id="maintenance-feedback" role="status" aria-live="polite" hidden></p><p id="restart-feedback" role="status" aria-live="polite" hidden></p></details></section>
<footer>For VE.Bus health, fault reports and detailed readback, open <a href="/diagnostics">Diagnostics</a>.</footer>
</main></template>
<script>
consoleViews.page("/inverter","Inverter controls","operating",1000,function(scope,fetch,lifetime){
)HTML"
#include "operating_controls.inc"
R"HTML(

const supportForm=$('support-form'),supportFields=$('support-fields');
const supportInputs=Array.from(supportForm.querySelectorAll('[name]'));
let supportSaved=null,supportSaving=false,supportReading=false,nextSupportRead=0,supportVersion=0;
const supportModeHints=['BatteryLife adjusts the discharge threshold based on recent charging and keeps it at or above the minimum SOC.',
    'Discharge stops at the minimum SOC. Slow charging from the grid starts five percentage points below it.',
    'Charges up to the configured limits and prevents discharge while the grid is available.',
    'Uses the grid setpoint and the controls below. The external controller manages SOC and schedules.'];
function supportValue(input){
    if(input.validity.badInput)return NaN;
    if(input.value==='')return input.required?NaN:-1;
    return Number(input.value);
}
function supportEdits(){
    return supportInputs.filter(input=>supportValue(input)!==supportSaved[input.name]);
}
function updateSupportForm(){
    const noImportLimit=$('support-import').value==='';
    $('support-peak').disabled=noImportLimit;
    const override=!noImportLimit && $('support-peak').value==='1' && supportSaved?.mode!==3;
    $('reserve-help').textContent=t(override?'Peak shaving may use the battery below this reserve to limit grid import.':
        supportModeHints[supportSaved?.mode]||'Minimum SOC (unless grid fails)');
    supportForm.querySelector('button').disabled=!supportSaved||supportSaving||!supportEdits().some(input=>!input.disabled);
}
function fillSupport(settings,preserveEdits){
    const edits=preserveEdits&&supportSaved?supportEdits():[];
    for(const input of supportInputs){
        const value=settings[input.name];
        if(typeof value!=='number'||!Number.isFinite(value))throw Error('Controller unavailable');
        if(!edits.includes(input))input.value=!input.required&&value===-1?'':String(value);
    }
    const l=settings.limits;
    for(const [id,max,signed] of [['grid-target',l.grid_w,true],['support-import',l.grid_w,false],['support-power',l.discharge_w,false]]){
        const input=$(id);
        input.disabled=max<0;
        if(max>=0){input.min=signed?-max:0;input.max=max}
        else {input.removeAttribute('max');input.removeAttribute('min')}
        // Preserve the configured value on a smaller inverter. Allow other
        // fields to be saved while this unchanged legacy value is displayed.
        input.setAttribute('aria-description',max>=0?fmt('{minimum}–{maximum} {unit}',{minimum:input.min,maximum:max,unit:'W'}):t('Range unavailable'));
    }
    const range=$('support-range'),maximum=l.discharge_w;
    const heatMessage=['','Waiting for the temperature warning to clear.','Low-load temperature warning cleared. Grid Support is limited to half power.','Repeated overheating at low load. Grid Support is disabled. Investigate the cause.'][l.low_heat];
    $('low-heat-message').textContent=heatMessage?t(heatMessage):'';
    $('low-heat-message').hidden=!heatMessage;
    $('reset-heat').hidden=!(l.low_heat===2||l.low_heat===3);
    $('reset-heat').disabled=!l.heat_reset_ready;
    range.textContent=maximum<0?t('Range unavailable'):fmt('{minimum}–{maximum} {unit}',{minimum:0,maximum,unit:'W'});
    if(l.peak_s>0){
        range.textContent+=' · '+fmt('Up to {peak} W for {seconds} s, then {continuous} W. An overload warning reduces support in 1000 W steps. A temperature warning above {threshold} W caps support at {reduced} W. At or below the threshold or on an alarm, support stops.',{peak:maximum,seconds:l.peak_s,continuous:l.continuous_w,threshold:l.continuous_w*0.8,reduced:l.continuous_w*0.6});
        if(l.warning_support_w>=0)range.textContent+=' · '+fmt('Temporary battery support limit: {watts} W',{watts:l.warning_support_w});
    }
    if(maximum>=0 && settings.max_discharge>maximum)range.textContent+=' · '+fmt('Please enter {maximum} W or less.',{maximum});
    supportSaved=settings;
    supportFields.disabled=false;
    updateSupportForm();
}
async function pollSupport(signal){
    if(supportSaving||supportReading||Date.now()<nextSupportRead)return;
    nextSupportRead=Date.now()+10000;supportReading=true;
    const version=supportVersion;
    try{const settings=await readEssSettings(signal);if(!signal?.aborted && version===supportVersion)fillSupport(settings,true)}
    catch{supportFields.disabled=true;feedback('support-status','Controller unavailable',true)}
    finally{supportReading=false}
}
supportForm.oninput=()=>{feedback('support-status','');updateSupportForm()};
$('reset-heat').onclick=async()=>{
    $('reset-heat').disabled=true;
    try {
        const r=await fetch('/api/device/grid-support/reset-heat',{method:'POST'});
        if(!r.ok)throw Error('Request refused');
        fillSupport(await readEssSettings(),true);
    }catch(e){feedback('support-status',e.message,true)}
};
supportForm.onsubmit=async e=>{
    e.preventDefault();
    if(!supportSaved||supportFields.disabled||supportSaving||supportEdits().some(input=>!input.disabled&&!input.reportValidity()))return;
    const changes=new URLSearchParams();
    for(const input of supportEdits())if(!input.disabled)changes.set(input.name,String(supportValue(input)));
    if(!changes.size)return;
    supportVersion++;supportSaving=true;supportFields.disabled=true;
    try{
        const r=await fetch('/api/ess',{method:'POST',body:changes}),reply=await r.json();
        if(!r.ok||!reply.ok)throw Error(reply.error||'Request refused');
        const saved=await readEssSettings();
        for(const [key,value] of changes)if(saved[key]!==Number(value))throw Error('The controller readback differs from the settings submitted.');
        fillSupport(saved,false);feedback('support-status',saved.ess_layout==='absent'?'Saved for when ESS is installed.':'Saved');
    }catch(error){feedback('support-status',error.message,true)}
    finally{supportSaving=false;supportFields.disabled=false;updateSupportForm()}
};
let first=true;
function paintOperating(state){$('support-ess-note').hidden=state.ess_layout!=='absent';showPowerAssist(state.ess_layout==='absent');$('aux-relay').textContent=t(state.aux_relay||'Unknown');acDisplay(state.ac_input);pvDisplay(state.pv_disable);$('reported-mode').textContent=t(state.mode_name);$('reported-current').textContent=state.current_a<0?'Unknown':fmt('{value} A',{value:state.current_a.toFixed(1)});
if(first){if(state.mode>=4)$('inverter-mode').value=state.mode_name;if(state.current_a>=0){$('current').value=state.current_a;first=false}}
$('range').textContent=state.minimum_a<0?'Waiting for the inverter’s current-limit range.':fmt(state.minimum_a>0?
'Reported range {minimum}–{maximum} A or 0 A. Zero changes grid/PowerAssist behaviour.':
'Reported range {minimum}–{maximum} A. Zero changes grid/PowerAssist behaviour.',{minimum:state.minimum_a.toFixed(1),maximum:state.maximum_a.toFixed(1)});
$('current').disabled=!state.current_adjustable;
if(state.maximum_a>=0)$('current').max=state.maximum_a;else $('current').removeAttribute('max');
$('mode-send').disabled=busy||!state.mode_adjustable;$('current-send').disabled=busy||!state.current_adjustable;
for(const k of ['restart_vebus','redetect_vebus'])$(k).disabled=busy||!state.available;
$('restart-controller').disabled=busy;
}
$('mode-form').onsubmit=async e=>{e.preventDefault();const m=$('inverter-mode').value;if(m==='Off'&&!await window.bzConfirm(t('Turn off the inverter/charger? AC-out loads may lose power.')))return;if(m==='Inverter only'&&!await window.bzConfirm(t('Switch to inverter only? The battery will supply AC-out loads.')))return;command('inverter_mode',m)};
$('current-form').onsubmit=e=>{e.preventDefault();command('ac_input_limit',$('current').value)};
const confirmations={restart_vebus:'Restart the VE.Bus system? AC output will be interrupted.',redetect_vebus:'Redetect the VE.Bus system? Bus control will pause during discovery.'};
for(const k of ['restart_vebus','redetect_vebus'])$(k).onclick=async()=>{if(confirmations[k]&&!await window.bzConfirm(t(confirmations[k])))return;command(k,'PRESS','maintenance-feedback')};
let assistData,assistBusy=false,assistDirty=false;
function showPowerAssist(visible){
    const section=$('assist-section');
    if(section.hidden===!visible)return;
    section.hidden=!visible;
    if(!visible){
        $('assist-panel').open=false;
        assistData=null;assistDirty=false;
        for(const id of ['power-assist','assist-boost','assist-save','assist-read'])$(id).disabled=true;
        $('assist-feedback').textContent='';
    }
}
function assistDisplay(j){if($('assist-section').hidden)return;assistData=j;const p=j.parameters||[],known=p.length===2&&p.every(x=>x.supported&&x.value!==null);
if(known){$('assist-boost').min=p[1].minimum;$('assist-boost').max=p[1].maximum;$('assist-boost').step=p[1].step}
if(known&&!assistDirty){$('power-assist').checked=!!p[0].value;$('assist-boost').value=p[1].value}
$('assist-enabled-read').textContent=known?(p[0].value?'Enabled':'Disabled'):'Unknown';$('assist-boost-read').textContent=known?p[1].value:'Unknown';
for(const k of ['power-assist','assist-boost','assist-save'])$(k).disabled=assistBusy||!known||!j.available;
$('assist-read').disabled=assistBusy;if(!assistBusy)$('assist-feedback').textContent=j.message;}
async function assistCached(){const r=await fetch('/api/assist',{cache:'no-store'});if(!r.ok)throw Error('PowerAssist settings unavailable');return r.json()}
async function assistAction(path,body){if(assistBusy||$('assist-section').hidden)return;let assistError='';assistBusy=true;$('assist-feedback').textContent='Waiting for inverter readback…';if(assistData)assistDisplay(assistData);
try{const r=await fetch(path,{method:'POST',body});const j=await r.json();if(!r.ok)throw Error(j.error||'Request refused');
let done=false;for(let i=0;i<20;i++){const status=await assistCached();assistDisplay(status);if(!['reading','writing','verifying'].includes(status.state)){if(status.state!=='done')throw Error(status.message);assistDirty=false;done=true;break}await new Promise(resolve=>setTimeout(resolve,1000))}if(!done)throw Error('Readback timed out; request was not repeated')}
catch(e){assistError=e.message}finally{assistBusy=false;if(assistData)assistDisplay(assistData);if(assistError)$('assist-feedback').textContent=assistError}}
for(const k of ['power-assist','assist-boost'])$(k).oninput=()=>assistDirty=true;
$('assist-read').onclick=async()=>{if(!assistDirty||await window.bzConfirm(t('Discard PowerAssist edits and read stored settings?'))){assistDirty=false;assistAction('/api/assist/read')}};
$('assist-form').onsubmit=async e=>{e.preventDefault();if(!assistData||assistBusy)return;const p=assistData.parameters;if(!await window.bzConfirm(t('Save PowerAssist settings and verify inverter readback?')))return;assistAction('/api/assist',new URLSearchParams({power_assist:$('power-assist').checked?'1':'0',boost_factor:$('assist-boost').value,base:p.map(x=>x.raw).join(',')}))};
$('restart-controller').onclick=async()=>{if(!await window.bzConfirm(t('Restart brain_zero? Local control will pause briefly.')))return;try{const r=await fetch('/api/system',{method:'POST',body:new URLSearchParams({reboot:'PRESS'})});const j=await r.json();feedback('restart-feedback',j.message||j.error,!r.ok)}catch(e){feedback('restart-feedback','Restart outcome unknown. Refresh before retrying.',true)}};
let acData=null,acBusy=false,acDirty=false,acBase,acExpiry;
const acFields={reconnect_soc:$('ac-soc'),reconnect_v:$('ac-voltage'),minutes:$('ac-minutes')};
const acPhases={connected:'Grid connected',islanded:'Running from battery',disconnecting:'Switching to battery',
    reconnecting:'Waiting for grid readback',unavailable:'AC input control unavailable',unsupported:'AC input control unsupported',initializing:'Waiting for grid readback'};
function acDisplay(j){
    if(acBusy)return;
    clearTimeout(acExpiry);
    acData=j||null;
    if(j)acExpiry=setTimeout(()=>acDisplay(null),5000);
    if(j && acDirty && acBase!==j.revision){
        acDirty=false;
        feedback('ac-feedback','AC-input settings changed; reload before saving',true);
    }
    if(j){acFields.reconnect_v.min=j.reconnect_min_v;acFields.reconnect_v.max=j.reconnect_max_v}
    if(j && !acDirty){
        for(const [key,input] of Object.entries(acFields))input.value=j.settings[key];
        acBase=j.revision;
    }
    acRender();
}
function acRender(){
    const j=acData,phase=j?.phase;
    const active=j?.requested && ['disconnecting','islanded'].includes(phase);
    const connected=phase==='connected' && j.grid_connected===true && j.ignored===false;
    const edit=connected && !j.requested && j.transport?.verified;
    const start=edit && j.can_enable && !acDirty;
    $('ac-status').textContent=t(acPhases[phase]||'Waiting for grid readback');
    $('ac-ignore').hidden=acBusy||!start;
    $('ac-reconnect').hidden=acBusy||!active;
    $('ac-limits').hidden=!edit;
    for(const input of Object.values(acFields))input.disabled=acBusy||!edit;
    $('ac-save').hidden=acBusy||!edit||!acDirty||!$('ac-settings').checkValidity();
    let help='';
    if(active){
        help=t('Return to grid ends this session and lets ESS use the grid again.');
        help+=' '+fmt('{seconds}s remaining',{seconds:j.remaining_s});
    }else if(connected && j.can_enable){
        help=fmt('Your loads will run on battery power for up to {minutes} min. Grid power returns sooner at {soc}% or {volts} V, or when charging starts.',{minutes:j.settings.minutes,soc:j.effective_soc_floor,volts:j.settings.reconnect_v});
    }else if(connected){
        help=t(j.start_blocked||'Wait for confirmed grid connection, fresh SOC above floor + 2%, and idle controls');
    }else if(phase==='reconnecting'){
        help=t('Waiting for the inverter to confirm grid power.');
    }
    $('ac-help').textContent=help;
}

$('ac-settings').oninput=()=>{
    if(!acData)return;
    acDirty=Object.entries(acFields).some(([key,input])=>input.valueAsNumber!==acData.settings[key]);
    if(!acDirty)acBase=acData.revision;
    acRender();
};
async function acPost(button,settings,fields){
    if(!acData||acBusy||button.hidden||button.disabled)return;
    const base=settings?acBase:acData.revision;
    acBusy=true;clearTimeout(acExpiry);acRender();feedback('ac-feedback','');
    try{
        const r=await fetch('/api/ac-input'+(settings?'/settings':''),{method:'POST',body:new URLSearchParams({...fields,base})});
        const reply=await r.json();
        if(!r.ok||!reply.ok)throw Error(reply.error||'Request refused');
        if(settings){acDirty=false;feedback('ac-feedback',reply.message)}
    }catch(e){feedback('ac-feedback',e.message||'Outcome unknown; check readback before retrying',true)}
    finally{acBusy=false;acDisplay(null);await refresh()}
}
$('ac-ignore').onclick=async()=>{if(await window.bzConfirm($('ac-help').textContent))acPost($('ac-ignore'),false,{ignore:1})};
$('ac-reconnect').onclick=()=>acPost($('ac-reconnect'),false,{ignore:0});
$('ac-settings').onsubmit=e=>{
    e.preventDefault();
    acPost($('ac-save'),true,Object.fromEntries(Object.entries(acFields).map(([key,input])=>[key,input.value])));
};
let pvData=null,pvBusy=false,pvDirty=false,pvBase,pvExpiry;
function pvDisplay(j){
    if(pvBusy)return;
    clearTimeout(pvExpiry);
    pvData=j||null;
    if(j)pvExpiry=setTimeout(()=>pvDisplay(null),5000);
    pvRender();
}
function pvRender(){
    const j=pvData;
    const start=j?.can_enable===true;
    const restore=j?.requested===true || (j?.transport?.supported===true && j.disabled===true);
    const section=$('pv-section');
    section.hidden=!start&&!restore;
    if(section.hidden){
        $('pv-panel').open=false;
        pvDirty=false;
        $('pv-feedback').textContent='';
    }
    $('pv-disable').hidden=!start;
    $('pv-restore').hidden=!restore;
    $('pv-settings').hidden=!start;
    $('pv-disable').disabled=!start||pvDirty;
    $('pv-restore').disabled=!restore;
    if(section.hidden)return;
    const phases={disabled:'PV restriction confirmed',enabled:'PV restriction cleared',disabling:'Disabling PV',restoring:'Restoring PV',unavailable:'PV control unavailable',initializing:'Waiting for PV readback'};
    $('pv-status').textContent=[t(phases[j.phase]),j.requested?fmt('{seconds}s remaining',{seconds:j.remaining_s}):''].filter(Boolean).join(' · ');
    $('pv-blocked').textContent=t(j.transport.error);$('pv-blocked').hidden=!j.transport.error;
    if(!start || pvBase!==j.revision)pvDirty=false;
    if(!pvDirty){$('pv-seconds').value=j.settings.seconds;pvBase=j.revision}
    $('pv-disable').disabled=!start||pvDirty;
    $('pv-save').hidden=!pvDirty;
    $('pv-save').disabled=!start||!pvDirty||!$('pv-seconds').validity.valid;
}
$('pv-seconds').oninput=()=>{
    if(!pvData)return;
    pvDirty=$('pv-seconds').valueAsNumber!==pvData.settings.seconds;
    pvRender();
};
async function pvPost(button,settings,fields){
    if(pvBusy||!pvData||$('pv-section').hidden||button.hidden||button.disabled)return;
    const base=settings?pvBase:pvData.revision;
    pvBusy=true;clearTimeout(pvExpiry);
    for(const id of ['pv-disable','pv-restore','pv-save','pv-seconds'])$(id).disabled=true;
    try{
        const r=await fetch('/api/pv-disable'+(settings?'/settings':''),{method:'POST',body:new URLSearchParams({...fields,base})});
        const j=await r.json();
        $('pv-feedback').textContent=r.ok&&!settings?'':t(j.message||j.error);
        if(r.ok&&settings)pvDirty=false;
    }catch(e){$('pv-feedback').textContent=t('Outcome unknown; check readback before retrying')}
    finally{
        pvData=null;pvBusy=false;$('pv-seconds').disabled=false;
        await refresh();
    }
}
$('pv-disable').onclick=async()=>{
    if(pvData?.can_enable && await window.bzConfirm(fmt('Raise the AC output frequency for up to {seconds} seconds? This stops compatible solar and affects connected appliances.',{seconds:pvData.settings.seconds})))
        pvPost($('pv-disable'),false,{disable:1});
};
$('pv-restore').onclick=()=>pvPost($('pv-restore'),false,{disable:0});
$('pv-settings').onsubmit=e=>{e.preventDefault();pvPost($('pv-save'),true,{seconds:$('pv-seconds').value})};

const panel=$('assist-panel');
panel.addEventListener('toggle',()=>{
    if(panel.open && !$('assist-section').hidden && !assistBusy)
        assistCached().then(assistDisplay).catch(e=>feedback('assist-feedback',e.message,true));
});
lifetime.addEventListener('abort',()=>{clearTimeout(acExpiry);clearTimeout(pvExpiry)},{once:true});
return {lock(){nextSupportRead=0;supportFields.disabled=true;acDisplay(null);pvDisplay(null)},
    async read(signal){
        const [ok]=await Promise.all([busy?false:refresh(signal),pollSupport(signal)]);
        if(!ok)throw Error('Inverter status unavailable');
    }};

});
</script>)HTML"
