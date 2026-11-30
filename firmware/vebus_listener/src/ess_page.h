// Included in the shared console document as adjacent C++ string literals.
R"HTML(<style id="ess-style" media="not all">
:root{--bg:#f5f6f8;--card:#fff;--ink:#1d2430;--muted:#687180;--line:#e2e5ea;--bad:#c62828;--a:#2463eb;--hi:#eef3ff}
@media (prefers-color-scheme:dark){:root{--bg:#101318;--card:#191e25;--ink:#e6e9ee;--muted:#98a2ae;--line:#29303a;--bad:#f85149;--a:#6ea8fe;--hi:#1c2738}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
a{color:var(--a)}
header{display:flex;flex-wrap:wrap;gap:4px 16px;align-items:baseline;justify-content:space-between;padding:14px 16px 0;max-width:900px;margin:auto}
h1{font-size:18px;margin:0}header a,#status{font-size:13px}#status{color:var(--muted);margin:4px 0 0}
main{padding:4px 16px 24px;max-width:900px;margin:auto}
h2{font-size:12px;margin:18px 0 8px;color:var(--muted);font-weight:600;text-transform:uppercase;letter-spacing:.05em}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:6px 12px;min-width:0}
.s{font-size:12px;color:var(--muted)}
.row{display:flex;flex-wrap:wrap;align-items:center;gap:6px 10px;padding:9px 0;border-top:1px solid var(--line)}
.row:first-child{border-top:0}.row[hidden]{display:none}
.name{flex:1 1 230px;display:flex;gap:8px;align-items:center}
.hint{flex-basis:100%;font-size:12px;color:var(--muted)}
input,select,button{font:inherit;color:var(--ink)}
input[type=number],input[type=text],input[type=time],select{padding:5px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg)}
input[type=number]{width:96px}input:disabled{opacity:.4}input[type=checkbox]{width:18px;height:18px;margin:0}
input:invalid{border-color:var(--bad)}
.wrap{overflow-x:auto}table{border-collapse:collapse;width:100%;min-width:620px}
th,td{text-align:left;padding:7px 6px;border-top:1px solid var(--line);white-space:nowrap}
th{font-size:12px;color:var(--muted);font-weight:600;border-top:0}
tr.active td{background:var(--hi)}td input[type=number]{width:70px}td input[type=text]{width:72px}
.cell-label{display:none}
@media(max-width:640px){#sched{min-width:0}#sched thead{display:none}#sched tbody{display:block}
#sched tr{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px 12px;padding:12px 6px;border-top:1px solid var(--line)}
#sched tr:first-child{border-top:0}#sched tr.active{background:var(--hi)}#sched tr.active td{background:none}
#sched td{display:flex;flex-wrap:wrap;align-items:center;gap:4px 8px;min-width:0;padding:0;border:0;white-space:normal}
#sched td:first-child{font-weight:600}#sched .cell-label{display:block;flex-basis:100%;font-size:12px;color:var(--muted)}
#sched td:first-child .cell-label{display:inline;flex-basis:auto;font-size:inherit;color:inherit}
#sched td:has(>input[type=checkbox]) .cell-label{flex:1 1 0;font-size:inherit;color:var(--ink)}
#sched select,#sched input[type=time],#sched input[type=text]{width:100%}}
.bar{position:sticky;bottom:0;background:var(--bg);padding:12px 0;display:flex;flex-wrap:wrap;gap:10px;align-items:center}
button{padding:7px 16px;border:1px solid var(--line);border-radius:6px;background:var(--card);cursor:pointer}
button[type=submit]{background:var(--a);border-color:var(--a);color:#fff}
footer{max-width:900px;margin:auto;padding:0 16px 20px;color:var(--muted);font-size:12px}

.schedule-fold{margin:18px 0 8px}.schedule-fold>summary{cursor:pointer;font-weight:600;padding:8px 0}.schedule-fold[open]>summary{margin-bottom:6px}
</style>
<section id="ess-view" hidden>
<header><h1>ESS settings</h1><a href="/diagnostics">Diagnostics</a></header>
<main>
<p id="status" role="status">Loading ESS status…</p>
<h2>Inverter access</h2>
<div class="card">
<label for="inverter-access">Mode</label>
<select id="inverter-access" disabled><option value="0">Monitor only</option><option value="1">Monitor and change settings</option><option value="2">Control my inverter</option></select>
<p id="access-help" class="s"></p><button type="button" id="save-access" disabled>Save</button>
<span id="access-message" role="status"></span></div>
<form id="f" autocomplete="off" novalidate><fieldset id="ess-fields" style="border:0;padding:0;margin:0" disabled>
<h2>ESS control</h2>
<div class="card">
<div class="row"><label class="name" for="run">Start ESS</label><input type="checkbox" id="run" name="run">
<span class="hint">The controller yields to Venus when it detects an MK3 master.</span></div>
</div>
<h2>ESS mode</h2>
<div class="card">
<div class="row"><label class="name" for="mode">Mode</label><select id="mode" name="mode">
<option value="0">Optimized (with BatteryLife)</option><option value="1">Optimized (without BatteryLife)</option>
<option value="2">Keep batteries charged</option><option value="3">External control</option></select>
<span class="hint" id="mode-hint"></span></div>
<div class="row"><a href="/inverter#grid-support">Grid Support</a></div>
<div class="row ext"><label class="name" for="ext_no_charge">Disable charge</label><input type="checkbox" id="ext_no_charge" name="ext_no_charge"></div>
<div class="row ext"><label class="name" for="ext_no_feed_in">Disable feed-in and discharge</label><input type="checkbox" id="ext_no_feed_in" name="ext_no_feed_in"></div>
</div>
<details class="schedule-fold"><summary>Scheduled charge levels</summary>
<div class="card"><div class="wrap"><table id="sched"><thead><tr><th>#</th><th>On</th><th>Day</th><th>Start</th><th>Duration</th><th>Charge to</th><th>Discharge above it</th><th>Grid after target</th></tr></thead><tbody></tbody></table></div>
<p class="s"><strong>Grid after target</strong> supplies loads from the grid after reaching the target, until the window ends. It takes priority over allowing discharge.</p>
<p class="s">Schedules apply in the optimized ESS modes. Windows can run past midnight, and the first active row takes priority. A 100% target charges for the full window.</p></div></details>
<h2>Battery voltage protection</h2>
<div class="card">
<div class="row"><label class="name" for="voltage_hold_enabled">Use grid power for loads when the battery is low</label><input type="checkbox" id="voltage_hold_enabled" name="voltage_hold_enabled" aria-describedby="hold-help">
<span class="hint" id="hold-help">Grid charging waits for a charge window. If battery voltage stays at or below this threshold for 5 seconds, the grid takes over the loads until the next charge window.</span>
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(<span class="hint">Surplus solar on AC-out can still charge the battery.</span>
)HTML"
#endif
R"HTML(</div>
<div class="row"><label class="name" for="voltage_hold_v">Switch to grid at</label><input type="number" id="voltage_hold_v" name="voltage_hold_v" step="0.01" placeholder="V" required disabled> V
<span class="hint" id="voltage-range"></span><span class="hint" id="voltage-hold-status">Waiting for controller status</span></div>
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(<div class="row"><label class="name" for="voltage_release_v">Switch back above</label><input type="number" id="voltage_release_v" name="voltage_release_v" step="0.01" placeholder="V" disabled> V
<span class="hint">Leave blank to wait for the next charge window. To resume battery use sooner, enter a voltage. The battery must stay above it for 30 seconds.</span></div>
)HTML"
#endif
R"HTML(</div>
<h2>Limits</h2>
<div class="card">
<div class="row"><label class="name"><input type="checkbox" data-limit="max_feed_in">Limit system feed-in</label><input type="number" id="max_feed_in" name="max_feed_in" min="0" step="1"> W
<span class="hint">Limits exports to the grid, including the grid setpoint.</span></div>

</div>
<div class="bar"><button type="submit">Save</button><button type="button" id="reload">Discard changes</button><span id="msg" class="s"></span></div>
</fieldset></form>
</main>

<script>
(()=>{
const $=id=>document.getElementById(id),F=$("f"),E=k=>F.elements[k];
const t=text=>typeof text==="string"?(window.bzText?.(text)??text):text;
const fmt=(template,values)=>window.bzFormat?.(template,values)??template.replace(/\{(\w+)\}/g,(match,key)=>values[key]??match);
const DAYS=["Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Every day","Weekdays","Weekends","Monthly, the 1st"];
const LIMITS=["max_feed_in"];
let loadedThresholds={};
function unchangedLegacyValue(input){
    if(input.validity.badInput || input.value==="")return false;
    if(input.name==="max_feed_in")return limitBox("max_feed_in").checked && input.valueAsNumber===loadedThresholds.max_feed_in;
    if(!E("voltage_hold_enabled").checked || !loadedThresholds.voltage_hold_cv)return false;
    const key={voltage_hold_v:"voltage_hold_cv",voltage_release_v:"voltage_release_cv"}[input.name];
    return key && Math.round(input.valueAsNumber*100)===loadedThresholds[key];
}
const MODE_HINT=["BatteryLife adjusts the discharge threshold based on recent charging and keeps it at or above the minimum SOC.",
"Discharge stops at the minimum SOC. Slow charging from the grid starts five percentage points below it.",
"Charges up to the configured limits and prevents discharge while the grid is available.",
"Uses the grid setpoint and the controls below. The external controller manages SOC and schedules."];
const hm=s=>String(Math.floor(s/3600)).padStart(2,"0")+":"+String(Math.floor(s%3600/60)).padStart(2,"0");
const tb=document.querySelector("#sched tbody");
for(let i=1;i<=5;i++){const tr=document.createElement("tr");tr.id="r"+i;tr.innerHTML=
'<td><span class="cell-label">#</span>'+i+'</td><td><input type="checkbox" id="s'+i+'_on" name="s'+i+'_on"><label class="cell-label" for="s'+i+'_on">On</label></td>'+
'<td><label class="cell-label" for="s'+i+'_day">Day</label><select id="s'+i+'_day" name="s'+i+'_day" aria-label="day">'+DAYS.map((d,k)=>'<option value="'+k+'">'+d+"</option>").join("")+"</select></td>"+
'<td><label class="cell-label" for="s'+i+'_start">Start</label><input type="time" id="s'+i+'_start" name="s'+i+'_start" aria-label="start" required></td>'+
'<td><label class="cell-label" for="s'+i+'_duration">Duration</label><input type="text" id="s'+i+'_duration" name="s'+i+'_duration" aria-label="duration" pattern="([01]?[0-9]|2[0-3]):[0-5][0-9]|24:00" placeholder="h:mm" required></td>'+
'<td><label class="cell-label" for="s'+i+'_soc">Charge to</label><input type="number" id="s'+i+'_soc" name="s'+i+'_soc" aria-label="target SOC" min="0" max="100" step="1" required> %</td>'+
'<td><input type="checkbox" id="s'+i+'_discharge" name="s'+i+'_discharge" aria-label="discharge above the target"><label class="cell-label" for="s'+i+'_discharge">Discharge above it</label></td>'+
'<td><input type="checkbox" id="s'+i+'_grid_after_target" name="s'+i+'_grid_after_target"><label class="cell-label" for="s'+i+'_grid_after_target">Grid after target</label></td>';tb.appendChild(tr)}
document.addEventListener("DOMContentLoaded",()=>{for(let i=1;i<=5;i++){
E("s"+i+"_on").setAttribute("aria-label",fmt("window {slot} on",{slot:i}));
E("s"+i+"_grid_after_target").setAttribute("aria-label",fmt("Schedule {slot}. After reaching the target, supply loads from grid until End",{slot:i}));
}},{once:true});
function showMode(){const m=+E("mode").value;document.querySelectorAll(".ext").forEach(e=>e.hidden=m!=3);$("mode-hint").textContent=MODE_HINT[m]}
function limitBox(k){return document.querySelector('[data-limit="'+k+'"]')}
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(function showVoltageHold(){const off=!E("voltage_hold_enabled").checked;E("voltage_hold_v").disabled=off;E("voltage_release_v").disabled=off}
)HTML"
#else
R"HTML(function showVoltageHold(){E("voltage_hold_v").disabled=!E("voltage_hold_enabled").checked}
)HTML"
#endif
R"HTML(function fill(s){
loadedThresholds=s;
E("run").checked=!!s.run;E("mode").value=s.mode;
E("ext_no_charge").checked=!!s.ext_no_charge;E("ext_no_feed_in").checked=!!s.ext_no_feed_in;
E("voltage_hold_enabled").checked=!!s.voltage_hold_cv;
E("voltage_hold_v").value=s.voltage_hold_cv?(s.voltage_hold_cv/100).toFixed(2):"";
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(E("voltage_release_v").value=s.voltage_release_cv?(s.voltage_release_cv/100).toFixed(2):"";
)HTML"
#endif
R"HTML(showVoltageHold();
LIMITS.forEach(k=>{const on=s[k]>=0;limitBox(k).checked=on;if(on||E(k).value==="")E(k).value=on?s[k]:0;E(k).disabled=!on});
s.schedules.forEach((w,j)=>{const p="s"+(j+1)+"_";E(p+"on").checked=!!w.on;E(p+"day").value=w.day;E(p+"start").value=hm(w.start);
E(p+"duration").value=hm(w.duration);E(p+"soc").value=w.soc;E(p+"discharge").checked=!!w.discharge;E(p+"grid_after_target").checked=!!s.schedule_grid_after_target?.[j]});
showMode()}
function showStatus(message){const status=$("status");if(status.textContent!==message)status.textContent=message}
function highlightSchedule(slot){
for(let i=1;i<=5;i++){const row=$("r"+i),active=slot==i-1;row.classList.toggle("active",active);row.setAttribute("aria-current",String(active))}}
function live(st,s){
const controlling=st.run&&st.ctl==="writing",slot=controlling?st.schedule:-1;
const status=[t(st.ctl==="paused"?"Venus (MK3) is in control":savedAccess===0?"Monitor only":savedAccess===1?"Monitor and change settings":!st.run?"ESS is off":controlling?"ESS active":"Waiting for inverter control")];
if(slot>=0)status.push(fmt("Charge window {slot}",{slot:slot+1}));
if(controlling&&st.grid_hold)status.push(t("Grid hold requested"));
else if(controlling&&st.charging)status.push(t("Charging requested"));
showStatus(status.join(" · "));
highlightSchedule(slot);
$("voltage-hold-status").textContent=!s.voltage_hold_cv?"Off":!controlling?"Waiting for ESS control":
st.voltage_hold_confirmed?"Grid supply confirmed":st.voltage_hold?t("Low-voltage hold active. Grid supply requested."):
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(st.charge_inhibited?"Grid charging paused until the next window":"Scheduled charge window";
)HTML"
#else
R"HTML(st.charge_inhibited?"Charging paused until the next window":"Scheduled charge window";
)HTML"
#endif
R"HTML(}
let timeZoneChecked=false;
async function detectTimeZone(status){
    if(timeZoneChecked)return;
    timeZoneChecked=true;
    if(status.detect_time_zone!==true)return;
    try{
        const zone=Intl.DateTimeFormat().resolvedOptions().timeZone;
        if(zone)await fetch("/api/device/timezone",{method:"POST",mode:"same-origin",body:new URLSearchParams({zone})});
    }catch{
        // A failed detection should not interrupt ESS status or settings.
    }
}
const accessSelect=$("inverter-access"),applyAccess=$("save-access");
let savedAccess=null,needsFill=true,readVersion=0;
function showAccess(){
    const hints=["Read measurements and download settings. With a GX connected, downloads use only free bus cycles.",
        "Read data and apply stored inverter settings you choose. ESS schedules and manual controls are paused.",
        "Allow ESS schedules, Grid Support, manual controls and stored settings changes."];
    $("access-help").textContent=t(hints[Number(accessSelect.value)]);
    applyAccess.disabled=savedAccess===null || Number(accessSelect.value)===savedAccess;
}
accessSelect.onchange=showAccess;
applyAccess.onclick=async()=>{
    accessSelect.disabled=applyAccess.disabled=true;
    try{
        const r=await fetch("/api/device/inverter-access",{method:"POST",body:new URLSearchParams({access:accessSelect.value})});
        const j=await r.json();if(!r.ok)throw Error(j.error||"Could not save settings.");
        await load(true);$("access-message").textContent=t("Saved");
    }catch(e){$("access-message").textContent=t(e.message)}
    finally{if(consoleViews.visible("/ess") && savedAccess!==null){accessSelect.disabled=false;showAccess()}}
};
async function load(full,signal){
    const version=++readVersion;
    const response=await fetch("/api/ess",{cache:"no-store",signal:signal??AbortSignal.timeout(4000)});
    if(!response.ok)throw Error("ESS request failed");
    const {settings,status,limits,inverter_access}=await response.json();
    if(version!==readVersion || signal?.aborted || !consoleViews.visible("/ess"))return settings;
    if (full || savedAccess!==inverter_access) {
        savedAccess=inverter_access;
        accessSelect.value=String(savedAccess);accessSelect.disabled=false;
        $("ess-fields").disabled=savedAccess!==2;showAccess();
    }
    for(const key of ["voltage_hold_v","voltage_release_v"]){
        const e=E(key);if(!e)continue;
        e.min=limits.min_cv/100;e.max=limits.max_cv/100;
    }
    $("voltage-range").textContent=limits.min_cv?fmt("{minimum}–{maximum} {unit}",{minimum:limits.min_cv/100,maximum:limits.max_cv/100,unit:"V"}):t("Range unavailable");
    E("max_feed_in").max=limits.grid_w;
    limitBox("max_feed_in").disabled=limits.grid_w<0 && settings.max_feed_in<0;
    E("voltage_hold_enabled").disabled=!limits.min_cv&&!settings.voltage_hold_cv;
    detectTimeZone(status);
    if(full || needsFill){fill(settings);needsFill=false;}
    live(status,settings);
    return settings;
}
function offline(){showStatus("Controller unavailable");highlightSchedule(-1);$("voltage-hold-status").textContent="Status unavailable"}
E("mode").addEventListener("change",showMode);
E("voltage_hold_enabled").addEventListener("change",showVoltageHold);
LIMITS.forEach(k=>limitBox(k).addEventListener("change",()=>{E(k).disabled=!limitBox(k).checked}));
F.addEventListener("submit",async e=>{e.preventDefault();
const bad=[...F.elements].find(x=>!x.disabled&&x.willValidate&&!x.checkValidity()&&!unchangedLegacyValue(x));
if(bad){bad.focus();$("msg").textContent="check the highlighted field";return}
const b=new URLSearchParams();b.set("run",E("run").checked?1:0);
b.set("voltage_hold_cv",E("voltage_hold_enabled").checked?Math.round(E("voltage_hold_v").valueAsNumber*100):0);
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(b.set("voltage_release_cv",!E("voltage_hold_enabled").checked||E("voltage_release_v").value===""?0:Math.round(E("voltage_release_v").valueAsNumber*100));
)HTML"
#endif
R"HTML(b.set("mode",E("mode").value);
["ext_no_charge","ext_no_feed_in"].forEach(k=>b.set(k,E(k).checked?1:0));
LIMITS.forEach(k=>b.set(k,limitBox(k).checked?E(k).value.trim():-1));
for(let i=1;i<=5;i++){const p="s"+i+"_";["on","discharge","grid_after_target"].forEach(k=>b.set(p+k,E(p+k).checked?1:0));["day","start","duration","soc"].forEach(k=>b.set(p+k,E(p+k).value.trim()))}
$("msg").textContent="saving…";
try{const r=await fetch("/api/ess",{method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded"},body:b});
const j=await r.json();if(!j.ok){$("msg").textContent=fmt("Refused. {reason}",{reason:t(j.error)});return}
const saved=await load(true),grid=saved.schedule_grid_after_target;
const verified=grid?.length===5&&grid.every((on,i)=>Number(on)===Number(b.get("s"+(i+1)+"_grid_after_target")));
$("msg").textContent=verified?fmt(saved.run?"Settings saved. ESS is on. {mode}":"Settings saved. ESS is off. {mode}",
{mode:t(E("mode").selectedOptions[0]?.textContent||"")}):"The controller readback differs from the settings submitted.";
}catch(err){$("msg").textContent="Could not verify the save. Reload to check the settings."}});
$("reload").addEventListener("click",()=>load(true).then(()=>$("msg").textContent="reloaded").catch(offline));
function lockEss(){
    ++readVersion;
    savedAccess=null;
    accessSelect.disabled=applyAccess.disabled=$("ess-fields").disabled=true;
    showStatus("Loading ESS status…");
}
consoleViews.register("/ess",5000,entering=>{
    if(entering){
        needsFill=true;
        $("msg").textContent=$("access-message").textContent="";
    }
    lockEss();
},signal=>load(false,signal),()=>{lockEss();offline()});
})();
</script></section>)HTML"
