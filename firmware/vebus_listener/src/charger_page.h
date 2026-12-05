R"HTML(<template id="charger-template">
<header><h1>Charger</h1></header>
<main><p id="availability" class="muted" role="status">Connecting…</p>
<section><form id="charge-power-form" data-setting="max_charge"><h2><label for="charge-power">Maximum battery charging power (W)</label></h2>
<div class="row"><input id="charge-power" type="number" min="0" step="1" placeholder="—" aria-describedby="charge-power-help charge-power-range" disabled><span>W</span><button id="charge-power-save" disabled>Save</button></div>
<p class="muted" id="charge-power-range">Range unavailable</p>
<p id="stored-charge-current" class="muted" hidden></p>
<p class="muted" id="charge-power-help">Saving watts also sets the inverter charge current using its battery voltage. Clearing the field removes only the ESS power limit.</p><p id="charge-power-status" role="status" hidden></p></form></section>
<section><form id="ess-limit-form" data-setting="charge_input_da"><h2><label for="ess-limit">Total AC input current limit (A)</label></h2>
<div class="row"><input id="ess-limit" type="number" min="0" step="0.1" placeholder="—" aria-describedby="ess-limit-help" disabled><span>A</span><button id="ess-limit-save" disabled>Save</button></div>
<p id="charger-ess-note" class="muted" hidden>This charging budget needs ESS. To change the MultiPlus AC input limit now, open <a href="/inverter">Inverter controls</a>.</p>
<p class="muted" id="ess-limit-help">House loads have priority. Grid charging tapers as total AC input approaches this current and stops when the loads use it all. Leave blank to follow the MultiPlus AC input limit.</p><p id="ess-limit-status" role="status" hidden></p></form></section>
<section><p>Reported charge stage: <output id="charge">Unknown</output></p>
<details id="charger-panel" open><summary>Stored charger settings <output id="charger-profile" class="muted" hidden></output></summary>
<p class="muted">These values are saved in the inverter. Actual charging can be limited by ESS, a BMS, temperature or the AC supply. Readback confirms the stored settings, not the instantaneous battery voltage or current.</p>
<form id="charger-form">
<div class="row"><label for="absorption_voltage">Absorption voltage<br><output id="read-absorption_voltage">Unknown</output></label><input id="absorption_voltage" type="number" step="0.01" disabled required><span>V</span><span id="range-absorption_voltage" class="muted"></span></div>
<div class="row"><label for="float_voltage">Float voltage<br><output id="read-float_voltage">Unknown</output></label><input id="float_voltage" type="number" step="0.01" disabled required><span>V</span><span id="range-float_voltage" class="muted"></span></div>
<div class="row"><button id="charger-save" disabled>Save charger settings</button><button id="charger-read" type="button">Read from inverter</button></div>
</form><p id="charger-feedback" role="status" aria-live="polite">Reading charger settings…</p><p id="charger-availability" class="muted"></p></details>
<hr style="border:0;border-top:1px solid var(--line);margin:24px 0"><details><summary>Equalization</summary>
<div class="row"><button id="equalize" type="button">Start equalization</button><button id="stop_equalize_absorption" type="button">Interrupt → absorption</button><button id="stop_equalize_float" type="button">Interrupt → float</button></div>
<p class="muted">Equalization is available when the charger is ready and outside bulk. Use it only when the battery manufacturer permits equalization. In an ESS system, solar chargers can add excessive current at the raised voltage.</p><p id="equalize-feedback" role="status" aria-live="polite" hidden></p></details></section>
</main></template>
<script>
consoleViews.page("/charger","Charger","operating",1000,function(scope,fetch,lifetime){
)HTML"
#include "operating_controls.inc"
R"HTML(

const voltageKeys=['absorption_voltage','float_voltage'];let chargerState,chargerTarget='',chargerBase=null,chargerDirty=false,chargerSending=false,chargerAwaiting=false,chargerPolling=false,chargerFeedbackUntil=0;
const chargerNames={absorption_voltage:'Absorption voltage',float_voltage:'Float voltage'};
function showPowerRange(j){
    const maximum=j?.max_power_w, input=$('charge-power');
    if(Number.isInteger(maximum)&&maximum>=0){
        input.max=maximum;
        $('charge-power-range').textContent=fmt('Please enter {maximum} W or less.',{maximum});
    }else{
        input.removeAttribute('max');
        $('charge-power-range').textContent=t('Range unavailable');
    }
    validatePowerInput();
}
function validatePowerInput(){
    const input=$('charge-power');
    input.setCustomValidity(input.validity.rangeOverflow ? $('charge-power-range').textContent : '');
}
$('charge-power').addEventListener('input',validatePowerInput);
async function saveChargePower(watts,status){
    if(watts>=0&&!$('charge-power').hasAttribute('max')){
        feedback(status,'Reading the inverter before saving');
        const state=await (await fetch('/api/charger',{cache:'no-store'})).json();
        if(!['reading','writing','verifying'].includes(state.state)){
            const started=await fetch('/api/charger/read',{method:'POST'});
            if(!started.ok){const error=await started.json();throw Error(error.error||'Charger settings unavailable')}
        }
        for(let n=0;n<40;n++){
            await new Promise(resolve=>setTimeout(resolve,500));
            const reply=await fetch('/api/charger',{cache:'no-store'});
            if(!reply.ok)throw Error('Charger settings unavailable');
            const read=await reply.json();
            if(read.state==='failed')throw Error(read.message);
            if(!['reading','writing','verifying'].includes(read.state) && read.available && Number.isInteger(read.max_power_w)){
                showPowerRange(read);break;
            }
        }
        if(!$('charge-power').hasAttribute('max'))throw Error(t('Range unavailable'));
        if(watts>Number($('charge-power').max))throw Error($('charge-power-range').textContent);
    }
    const r=await fetch('/api/charger/power',{method:'POST',body:new URLSearchParams({watts})});
    const result=await r.json();
    if(!r.ok||!result.ok)throw Error(result.error);
    if(result.job<0)return;
    feedback(status,'Reading the inverter before saving');
    for(let attempt=0;attempt<40;attempt++){
        await new Promise(resolve=>setTimeout(resolve,500));
        const reply=await fetch('/api/charger',{cache:'no-store'});
        if(!reply.ok)break;
        const job=await reply.json();
        if(job.job!==result.job)break;
        if(job.state==='failed')throw Error(job.message);
        if(job.state==='done'&&job.parameters.find(p=>p.key==='charge_current')?.value===result.amps)return;
    }
    throw Error('Could not verify the save. Reload to check the settings.');
}
function chargerDisplay(j){
const current=j.parameters.find(p=>p.key==='charge_current'),stored=$('stored-charge-current');
stored.hidden=!current?.supported||!Number.isFinite(current.value);
if(!stored.hidden)stored.textContent=fmt('Stored inverter charge limit: {amps} A',{amps:current.value});
showPowerRange(j);chargerState=j;const active=['reading','writing','verifying'].includes(j.state);
if(chargerAwaiting&&!active&&(j.state==='done'||j.state==='failed')){chargerAwaiting=false;if(j.state==='done')chargerDirty=false}
const target=j.nominal_voltage?`${j.product_id}/${j.firmware}/${j.nominal_voltage}`:'';
const voltages=j.parameters.filter(p=>voltageKeys.includes(p.key));
const valid=!!target&&j.parameters.length===3&&['charge_current',...voltageKeys].every(key=>j.parameters.some(p=>p.key===key&&p.supported&&p.value!==null));
if(target!==chargerTarget||!valid){chargerTarget=target;chargerBase=null;chargerDirty=false}
const profile=$('charger-profile');profile.hidden=!target;profile.textContent=target?'· '+fmt('{value} {unit}',{value:j.nominal_voltage,unit:'V'}):'';
if(valid&&!chargerDirty&&!active){for(const p of voltages)$(p.key).value=p.value.toFixed(2);chargerBase=j.parameters}
for(const p of voltages){
$('read-'+p.key).textContent=p.value===null?'Unknown':fmt(p.verified?'{value} {unit} · readback verified':'{value} {unit}',{value:p.value.toFixed(2),unit:'V'});
if(p.supported){$(p.key).min=p.minimum;$(p.key).max=p.maximum;$(p.key).step=p.step;$('range-'+p.key).textContent=fmt('{minimum}–{maximum} {unit}',{minimum:p.minimum,maximum:p.maximum,unit:'V'})}else $('range-'+p.key).textContent='Range unavailable';$(p.key).disabled=chargerSending||active||!j.available||!valid}
$('charger-save').disabled=busy||chargerSending||active||!j.available||!valid||!chargerBase;$('charger-read').disabled=busy||chargerSending||active;
$('charger-availability').textContent=t(j.reason);if(Date.now()>chargerFeedbackUntil){$('charger-feedback').textContent=j.saving&&j.changes?fmt('{message} ({confirmed}/{total} changes read back)',{message:t(j.message),confirmed:j.confirmed,total:j.changes}):t(j.message);$('charger-feedback').className=j.state==='failed'?'error':''}}
async function pollCharger(signal){if(chargerPolling)return false;chargerPolling=true;try{const r=await fetch('/api/charger',{cache:'no-store',signal});if(!r.ok)throw Error('Charger settings unavailable');const data=await r.json();if(signal?.aborted)return false;chargerDisplay(data);return true}catch(e){showPowerRange(null);$('stored-charge-current').hidden=true;$('charger-availability').textContent=e.message;$('charger-save').disabled=true;$('charger-read').disabled=true;for(const k of voltageKeys)$(k).disabled=true}finally{chargerPolling=false}}
async function postCharger(path,body){chargerSending=true;$('charger-save').disabled=$('charger-read').disabled=true;try{const r=await fetch(path,{method:'POST',body});const j=await r.json();$('charger-feedback').textContent=j.message||j.error;$('charger-feedback').className=r.ok?'':'error';chargerFeedbackUntil=Date.now()+1500;if(r.ok)chargerAwaiting=true}catch(e){$('charger-feedback').textContent='Connection lost; read from inverter before retrying';chargerFeedbackUntil=Date.now()+5000}finally{chargerSending=false;await pollCharger()}}
for(const k of voltageKeys)$(k).addEventListener('input',()=>chargerDirty=true);
$('charger-form').onsubmit=async e=>{e.preventDefault();if(!chargerState?.available||!chargerBase)return;const a=Number($('absorption_voltage').value),f=Number($('float_voltage').value);if(f>a){$('charger-feedback').textContent='Float voltage must not exceed absorption voltage';chargerFeedbackUntil=Date.now()+4000;return}
const changes=chargerBase.filter(p=>voltageKeys.includes(p.key)&&Number($(p.key).value)!==p.value).map(p=>fmt('{setting} · {before} → {after} {unit}',{setting:t(chargerNames[p.key]||p.key),before:p.value,after:$(p.key).value,unit:'V'}));
if(changes.length&&!await window.bzConfirm(fmt('Save these charger settings in the inverter?\n\n{changes}\n\nUse values approved for your battery. Each change will be read back.',{changes:changes.join('\n')})))return;
// The charger API checks all three original values before applying voltage edits.
const body=new URLSearchParams({base:chargerBase.map(p=>p.raw).join(','),charge_current:chargerBase.find(p=>p.key==='charge_current').value});for(const k of voltageKeys)body.set(k,$(k).value);postCharger('/api/charger',body)};
$('charger-read').onclick=()=>{chargerDirty=false;postCharger('/api/charger/read')};
function paintOperating(state){
$('charger-ess-note').hidden=state.ess_layout!=='absent';
$('ess-limit-help').hidden=state.ess_layout==='absent';
const input=$('ess-limit');
if(state.maximum_a>=0){input.max=state.maximum_a;if(input.dataset.loaded && !input.dataset.saving)input.disabled=$('ess-limit-save').disabled=false}
else {input.removeAttribute('max');input.disabled=$('ess-limit-save').disabled=true}
$('charge').textContent=t(state.charge_name);
$('equalize').disabled=busy||!state.can_equalize;
for(const k of ['stop_equalize_absorption','stop_equalize_float'])$(k).disabled=busy||!state.can_interrupt;
}
const confirmations={equalize:'Start equalization? This raises battery charging voltage. Continue only if the battery permits it. Solar chargers in an ESS system can add excessive current.'};
for(const k of ['equalize','stop_equalize_absorption','stop_equalize_float'])$(k).onclick=async()=>{if(confirmations[k]&&!await window.bzConfirm(t(confirmations[k])))return;command(k,'PRESS','equalize-feedback')};

let due=0,limitsLoaded=false;
const panel=$('charger-panel');
panel.addEventListener('toggle',()=>{if(panel.open)due=0});
return {lock(){due=0;limitsLoaded=false},async read(signal){
    const needsCharger=Date.now()>=due || chargerAwaiting ||
        (panel.open && ['reading','writing','verifying'].includes(chargerState?.state));
    const [ok,settings]=await Promise.all([busy?false:refresh(signal),needsCharger?pollCharger(signal):true,
        limitsLoaded?undefined:loadEssLimits(signal)]);
    if(!ok || !settings)throw Error('Charger settings unavailable');
    if(!signal.aborted){
        limitsLoaded=true;
        if(needsCharger)due=Date.now()+15000;
    }
}};

});
</script>)HTML"
