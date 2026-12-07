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
/* Charge windows share the ESS card palette and keep one editor in view. */
.schedule-fold{margin:18px 0 8px;--touch:44px}
.schedule-fold summary{cursor:pointer;list-style:none}
.schedule-fold summary::-webkit-details-marker{display:none}
.schedule-fold>summary,.window-summary{display:flex;align-items:center;gap:10px;min-height:var(--touch)}
.schedule-fold>summary{font-weight:650}
.schedule-fold>summary:after,.window-summary:after{content:"";width:7px;height:7px;border:solid var(--muted);border-width:0 2px 2px 0;transform:rotate(45deg);margin:-4px 4px 0 2px;flex:none}
.schedule-fold[open]>summary:after,.charge-window[open]>.window-summary:after{transform:rotate(225deg);margin-top:4px}
.schedule-count{margin-inline-start:auto;color:var(--muted);font-size:13px;font-weight:500}
#sched{background:var(--card);border:1px solid var(--line);border-radius:10px}
.charge-window+.charge-window{border-top:1px solid var(--line)}
.window-summary{padding:11px 12px;min-height:52px}
.window-copy{flex:1;min-width:0}.window-title{font-weight:600}
.window-time{display:block;color:var(--muted);font-size:13px;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
.window-value{color:var(--muted);font-size:13px;text-align:end}
.charge-window.enabled .window-value,.charge-window.active .window-title{color:var(--a)}
.window-value strong{display:block;color:var(--ink);font-size:16px}.window-value strong:empty,.window-time:empty{display:none}
.window-editor{padding:0 12px 12px;display:grid;gap:12px;border-top:1px solid var(--line)}
.window-editor label{min-width:0}.window-field{display:grid;gap:4px;color:var(--muted);font-size:13px}
.window-editor select,.window-editor input[type=time],.window-editor input[type=number]{width:100%;min-width:0;min-height:44px;font-size:16px}
.window-times{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}
.window-editor input[type=time]{display:block;appearance:none;-webkit-appearance:none}
.window-toggle{display:flex;align-items:center;gap:10px;min-height:44px;cursor:pointer}
.window-toggle input,.target-range{accent-color:var(--a)}
.window-enable{justify-content:space-between;font-weight:600}
.target-controls{display:flex;gap:12px;align-items:center}
.target-range{margin:0;min-width:0;flex:1;height:44px;direction:ltr}
.target-number{display:flex;align-items:center;gap:4px}.target-number input[type=number]{width:4.5em}
.window-behavior{display:flex;flex-wrap:wrap;gap:0 22px;border-top:1px solid var(--line)}
.schedule-fold :is(summary,input,select):focus-visible{outline:2px solid var(--a);outline-offset:2px}
.window-editor :is(input,select){scroll-margin-block:64px}
.bar{position:sticky;bottom:0;background:var(--bg);padding:12px 0;display:flex;flex-wrap:wrap;gap:10px;align-items:center}
button{padding:7px 16px;border:1px solid var(--line);border-radius:6px;background:var(--card);cursor:pointer}
button[type=submit]{background:var(--a);border-color:var(--a);color:#fff}
footer{max-width:900px;margin:auto;padding:0 16px 20px;color:var(--muted);font-size:12px}


</style>
<section id="ess-view" hidden>
<header><h1>ESS settings</h1><a href="/diagnostics">Diagnostics</a></header>
<main>
<p id="status" role="status">Loading ESS status…</p>
<p id="ess-setup" hidden>You can prepare settings here for when you install ESS. <a href="/multi">Inverter setup</a></p>
<h2>Inverter access</h2>
<div class="card">
<label for="inverter-access">Mode</label>
<select id="inverter-access" disabled><option value="0">Monitor only</option><option value="1">Monitor and change settings</option><option value="2">Control my inverter</option></select>
<p id="access-help" class="s"></p><button type="button" id="save-access" disabled>Save</button>
<span id="access-message" role="status"></span></div>
<form id="f" autocomplete="off" novalidate><fieldset id="ess-fields" style="border:0;padding:0;margin:0" disabled>
<h2>ESS control</h2>
<div class="card">
<div class="row"><label id="run-label" class="name" for="run">Start ESS</label><input type="checkbox" id="run" name="run">
<span class="hint">The controller yields to Venus when it detects an MK3 master.</span></div>
</div>
<h2>ESS mode</h2>
<div class="card">
<div class="row"><label class="name" for="mode">Mode</label><select id="mode" name="mode">
<option value="0">Optimized (with BatteryLife)</option><option value="1">Optimized (without BatteryLife)</option>
<option value="2">Keep batteries charged</option><option value="3">External control</option></select>
<span class="hint" id="mode-hint"></span></div>
<div class="row"><a href="/inverter#grid-support">Grid Support</a></div>
<div class="row"><label class="name" for="grid_ct">Victron CT at grid connection</label><input type="checkbox" id="grid_ct" name="grid_ct">
<span class="hint">For a single-phase grid CT wired to the MultiPlus-II Current Sense input. Save to enable or disable the inverter’s external current sensor.</span></div>
<div class="row"><label class="name" for="block_grid_charge">Block grid charging</label><input type="checkbox" id="block_grid_charge" name="block_grid_charge">
<span class="hint">Surplus solar can still charge the battery.</span></div>
<div class="row ext"><label class="name" for="ext_no_charge">Disable charge</label><input type="checkbox" id="ext_no_charge" name="ext_no_charge"></div>
<div class="row ext"><label class="name" for="ext_no_feed_in">Disable feed-in and discharge</label><input type="checkbox" id="ext_no_feed_in" name="ext_no_feed_in"></div>
</div>
<details class="schedule-fold"><summary><span>Scheduled charge levels</span><span class="schedule-count" id="window-count"></span></summary>
<div id="sched"></div>
<p class="s">Schedules apply in the optimized ESS modes. Windows can run past midnight, and the first active row takes priority. A 100% target charges for the full window.</p></details>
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
const DAY_SECONDS=86400;
function clockTime(seconds){
    const pad=n=>String(n).padStart(2,"0");
    return pad(Math.floor(seconds/3600))+":"+pad(Math.floor(seconds/60)%60)+(seconds%60?":"+pad(seconds%60):"");
}
function secondsOf(time){return time?time.split(":").reduce((total,n,i)=>total+Number(n)*[3600,60,1][i],0):NaN}
function durationOf(p){
    const start=secondsOf(E(p+"start").value),end=secondsOf(E(p+"end").value);
    return start===end?Number(E(p+"span").value):(end-start+DAY_SECONDS)%DAY_SECONDS;
}
const windows=$("sched");
for(let i=1;i<=5;i++){
    const p="s"+i+"_",win=document.createElement("details");
    win.id="r"+i;win.className="charge-window";win.name="ess-charge-window";win.dataset.slot=i;
    win.innerHTML=`<summary class="window-summary"><span class="window-copy"><span class="window-title"></span><span class="window-time"></span></span><span class="window-value"><strong></strong><span></span></span></summary>
    <div class="window-editor">
    <label class="window-enable window-toggle"><span>Enabled</span><input type="checkbox" name="${p}on"></label>
    <label class="window-field"><span>Day</span><select name="${p}day">${DAYS.map((day,k)=>`<option value="${k}">${day}</option>`).join("")}</select></label>
    <div class="window-times"><label class="window-field"><span>Start</span><input type="time" name="${p}start" required></label>
    <label class="window-field"><span>End</span><input type="time" name="${p}end" required></label></div>
    <label class="window-field" hidden><span>Duration</span><select name="${p}span"><option value="0">00:00</option><option value="86400">24:00</option></select></label>
    <div class="window-field"><label for="${p}soc">Charge to</label><div class="target-controls">
    <input class="target-range" type="range" name="${p}slider" min="0" max="100" aria-label="Charge to">
    <span class="target-number"><input id="${p}soc" name="${p}soc" type="number" inputmode="numeric" min="0" max="100" step="1" required>%</span></div></div>
    <div class="window-behavior"><label class="window-toggle"><input type="checkbox" name="${p}discharge"><span>Discharge above it</span></label>
    <label class="window-toggle"><input type="checkbox" name="${p}grid_after_target" aria-describedby="${p}grid-help"><span>Grid after target</span></label></div>
    <div id="${p}grid-help" class="s"><strong>Grid after target</strong> <span>supplies loads from the grid after reaching the target, until the window ends. It takes priority over allowing discharge.</span></div></div>`;
    windows.append(win);
}
function showWindow(i){
    const w=$("r"+i),p="s"+i+"_",start=E(p+"start").value,end=E(p+"end").value;
    const duration=durationOf(p),enabled=E(p+"on").checked,soc=E(p+"soc");
    const day=t(DAYS[Number(E(p+"day").value)]),hasTime=Boolean(start&&end);
    const overnight=hasTime && secondsOf(start)+duration>=DAY_SECONDS;
    const configured=hasTime && (duration>0 || enabled);
    w.classList.toggle("enabled",enabled);
    w.querySelector(".window-title").textContent=fmt("Charge window {slot}",{slot:i});
    w.querySelector(".window-time").textContent=configured?[day,start+"–"+end+(overnight?" · "+t("Next day"):"")].join(" · "):"";
    w.querySelector(".window-value strong").textContent=configured&&soc.validity.valid?soc.value+"%":"";
    w.querySelector(".window-value span").textContent=t(w.classList.contains("active")?"Active":enabled?"On":"Off");
    E(p+"span").closest("label").hidden=!hasTime || secondsOf(start)!==secondsOf(end);
    if(soc.value!=="" && soc.validity.valid){E(p+"slider").value=soc.value;E(p+"slider").setAttribute("aria-valuetext",soc.value+"%")}
}
function showWindowCount(){
    const enabled=windows.querySelectorAll(".window-enable input:checked").length;
    $("window-count").textContent=enabled+" / 5 · "+t("Enabled");
}
function editWindow(e){
    const n=e.target,w=n.closest(".charge-window");if(!w)return;
    const i=Number(w.dataset.slot),p="s"+i+"_";
    if(n===E(p+"slider"))E(p+"soc").value=n.value;
    showWindow(i);if(n===E(p+"on"))showWindowCount();
}
windows.addEventListener("input",editWindow);
windows.addEventListener("change",editWindow);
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
for(const k of ["grid_ct","block_grid_charge"]){E(k).closest(".row").hidden=!(k in s);E(k).checked=!!s[k]}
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
s.schedules.forEach((w,j)=>{
    const i=j+1,p="s"+i+"_",end=(w.start+w.duration)%DAY_SECONDS;
    E(p+"on").checked=!!w.on;E(p+"day").value=w.day;
    for(const [key,seconds] of [["start",w.start],["end",end]]){
        E(p+key).step=seconds%60?"1":"60";E(p+key).value=clockTime(seconds);
    }
    E(p+"span").value=w.duration===0?"0":String(DAY_SECONDS);
    E(p+"soc").value=w.soc;E(p+"discharge").checked=!!w.discharge;
    E(p+"grid_after_target").checked=!!s.schedule_grid_after_target?.[j];showWindow(i);
});
showWindowCount();showMode()}
function showStatus(message){const status=$("status");if(status.textContent!==message)status.textContent=message}
function highlightSchedule(slot){
for(let i=1;i<=5;i++){const row=$("r"+i),active=slot==i-1;if(row.classList.contains("active")!==active){row.classList.toggle("active",active);row.setAttribute("aria-current",String(active));showWindow(i)}}}
function live(st,s){
const missing=st.ess_layout==="absent";
$("ess-setup").hidden=!missing;
$("run-label").textContent=t(missing?"Start ESS when installed":"Start ESS");
const controlling=!missing&&st.run&&st.ctl==="writing",slot=controlling?st.schedule:-1;
const status=[t(missing?"ESS Assistant not installed":st.ctl==="paused"?"Venus (MK3) is in control":savedAccess===0?"Monitor only":savedAccess===1?"Monitor and change settings":!st.run?"ESS is off":controlling?"ESS active":"Waiting for inverter control")];
if(slot>=0)status.push(fmt("Charge window {slot}",{slot:slot+1}));
if(controlling&&st.grid_hold)status.push(t("Grid hold requested"));
else if(controlling&&st.charging)status.push(t("Charging requested"));
if(s.grid_ct&&st.run&&st.why)status.push(t(st.why));
showStatus(status.join(" · "));
highlightSchedule(slot);
$("voltage-hold-status").textContent=!s.voltage_hold_cv?"Off":missing?t("Inactive without ESS"):!controlling?"Waiting for ESS control":
st.voltage_hold_confirmed?"Grid supply confirmed":st.voltage_hold?t("Low-voltage hold active. Grid supply requested."):
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(s.block_grid_charge?"Grid charging blocked":st.charge_inhibited?"Grid charging paused until the next window":"Scheduled charge window";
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
    const {settings,status,limits,inverter_access,ct_save}=await response.json();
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
    if(!saving && ct_save && (ct_save.state==="pending" || watchedCtJob===ct_save.id && watchedCtJob)){
        $("msg").textContent=t(ct_save.message);
        watchedCtJob=ct_save.state==="pending"?ct_save.id:0;
    }
    ctMismatch=settings.grid_ct && status.why==="Save the Victron CT setting in ESS to enable the inverter sensor";
    live(status,settings);
    return settings;
}
function offline(){showStatus("Controller unavailable");highlightSchedule(-1);$("voltage-hold-status").textContent="Status unavailable"}
E("mode").addEventListener("change",showMode);
E("voltage_hold_enabled").addEventListener("change",showVoltageHold);
LIMITS.forEach(k=>limitBox(k).addEventListener("change",()=>{E(k).disabled=!limitBox(k).checked}));
let saving=false,ctMismatch=false,watchedCtJob=0;
F.addEventListener("submit",async e=>{e.preventDefault();if(saving)return;
const bad=[...F.elements].find(x=>!x.disabled&&x.willValidate&&!x.checkValidity()&&!unchangedLegacyValue(x));
if(bad){const win=bad.closest(".charge-window");if(win){windows.closest("details").open=true;win.open=true}bad.focus();$("msg").textContent="check the highlighted field";return}
const b=new URLSearchParams();b.set("run",E("run").checked?1:0);
b.set("voltage_hold_cv",E("voltage_hold_enabled").checked?Math.round(E("voltage_hold_v").valueAsNumber*100):0);
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(b.set("voltage_release_cv",!E("voltage_hold_enabled").checked||E("voltage_release_v").value===""?0:Math.round(E("voltage_release_v").valueAsNumber*100));
)HTML"
#endif
R"HTML(b.set("mode",E("mode").value);
["grid_ct","block_grid_charge","ext_no_charge","ext_no_feed_in"].filter(k=>k in loadedThresholds).forEach(k=>b.set(k,E(k).checked?1:0));
LIMITS.forEach(k=>b.set(k,limitBox(k).checked?E(k).value.trim():-1));
for(let i=1;i<=5;i++){const p="s"+i+"_";["on","discharge","grid_after_target"].forEach(k=>b.set(p+k,E(p+k).checked?1:0));["day","start","soc"].forEach(k=>b.set(p+k,E(p+k).value.trim()));b.set(p+"duration",durationOf(p))}
if(ctMismatch)b.set("verify_ct","1");
saving=true;
$("msg").textContent="saving…";
try{const r=await fetch("/api/ess",{method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded"},body:b});
const j=await r.json();if(!j.ok){$("msg").textContent=fmt("Refused. {reason}",{reason:t(j.error)});return}
let message=j.message;
if(j.ct_job){
    $("msg").textContent=t(message);
    const deadline=Date.now()+45000;
    for(;;){
        if(Date.now()>=deadline)throw Error("timeout");
        await new Promise(resolve=>setTimeout(resolve,500));
        const q=await fetch("/api/ess",{cache:"no-store",signal:AbortSignal.timeout(5000)});
        const job=(await q.json()).ct_save;
        if(job?.id!==j.ct_job)throw Error("unknown job");
        $("msg").textContent=t(job.message);
        if(job.state==="failed"){ $("msg").textContent=t(job.message);return }
        if(job.state==="done"){message=job.message;break}
    }
}
const saved=await load(true),grid=saved.schedule_grid_after_target;
const verified=grid?.length===5&&grid.every((on,i)=>Number(on)===Number(b.get("s"+(i+1)+"_grid_after_target")))&&
["grid_ct","block_grid_charge"].every(k=>!b.has(k)||Number(saved[k])===Number(b.get(k)));
$("msg").textContent=verified?t(message):t("The controller readback differs from the settings submitted.");
}catch(err){$("msg").textContent="Could not verify the save. Reload to check the settings."}finally{saving=false}});
$("reload").addEventListener("click",()=>load(true).then(()=>$("msg").textContent="reloaded").catch(offline));
function lockEss(){
    ++readVersion;
    savedAccess=null;
    $("ess-setup").hidden=true;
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
