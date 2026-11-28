#pragma once
#include <pgmspace.h>
#include "site_nav.h"
#ifdef BRAIN_ZERO_BLE
#include "language_assets_ble.h"
#else
#include "language_assets.h"
#endif

#define DEVICE_HEAD R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">)HTML" R"HTML(<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'none'; form-action 'self'">)HTML" R"HTML(<link rel="stylesheet" href="/brand/brand.css"><link rel="icon" href="/brand/brain-zero-icon.svg">)HTML" R"HTML(<link rel="stylesheet" href="/ui/settings.css">)HTML"

static const char DEVICE_CSS[] PROGMEM = R"CSS(:root{color-scheme:light dark;--bg:#f5f6f8;--card:#fff;--ink:#1d2430;--muted:#546173;--line:#dce2ea;--a:#2463eb}
@media(prefers-color-scheme:dark){:root{--bg:#101318;--card:#191e25;--ink:#e6e9ee;--muted:#a5afbe;--line:#333d4c;--a:#a0c5ff}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.5 system-ui,sans-serif}
main{max-width:760px;margin:auto;padding:18px 16px 32px}h1{font-size:26px;margin:4px 0 12px}h2{font-size:19px;margin:0 0 12px}h3{font-size:16px;margin:12px 0 4px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;margin:16px 0;padding:16px}
.config-files{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:2px 16px;align-items:center;background:var(--card);color:var(--a);border:1px solid var(--line);border-inline-start:4px solid currentColor;border-radius:10px;padding:14px 16px;margin-bottom:16px;text-decoration:none}
.config-files strong{font-size:17px}.config-files small{grid-column:1;color:var(--muted);font-size:14px}
.config-files::after{content:'';grid-column:2;grid-row:1/3;width:8px;height:8px;border-block-start:2px solid;border-inline-end:2px solid;transform:rotate(45deg)}
[dir=rtl] .config-files::after{transform:rotate(-45deg)}.config-files:hover strong,.config-files:focus-visible strong{text-decoration:underline}
form{display:grid;gap:8px}form label{display:grid;gap:3px}input,select,button{font:inherit;color:inherit;border:1px solid var(--line);border-radius:6px;padding:8px;background:var(--bg)}
input:not([type=checkbox]),select{width:min(100%,360px)}button{cursor:pointer;width:max-content;max-width:100%}button:disabled{opacity:.55;cursor:default}
a{color:var(--a)}p{margin:6px 0 12px}.note,small{color:var(--muted)}.actions{display:flex;gap:8px;flex-wrap:wrap}.info{overflow-wrap:anywhere}
dl{display:grid;grid-template-columns:minmax(105px,auto) 1fr;gap:3px 10px;margin:8px 0 14px}dd{margin:0;overflow-wrap:anywhere}
.advanced{border-top:1px solid var(--line);margin-top:12px;padding-top:12px}.advanced summary{cursor:pointer;font-weight:600;padding-block:5px}.advanced[open]>summary{margin-bottom:8px}
[hidden]{display:none!important}output{display:block;margin-top:6px;overflow-wrap:anywhere}#token-value{font:14px monospace;direction:ltr;user-select:all}
form label.bz-password-toggle{display:inline-flex;align-items:center;gap:.45em;width:max-content;min-height:28px}
)CSS";

static const char DEVICE_FORMS_JS[] PROGMEM = R"JS(const $=id=>document.getElementById(id);
const tr=s=>window.bzText?.(s)||s;
const fields=id=>$(id).elements;
const write=(id,msg)=>{$(id+'-message').textContent=tr(msg)};
async function api(path,data){
  const r=await fetch('/api/device'+path,data?{method:'POST',body:new URLSearchParams(data),signal:AbortSignal.timeout(10000)}:{cache:'no-store',signal:AbortSignal.timeout(4000)});
  if(r.status===401)throw Error('Sign in');
  const j=await r.json();
  if(!r.ok||j.ok===false)throw Error(j.error||'Request failed');
  return j;
}
function form(id, fn){$(id).addEventListener('submit',async e=>{e.preventDefault();const button=$(id).querySelector('button');button.disabled=true;
  try{await fn(fields(id))}catch(e){write(id,e.message)}finally{button.disabled=id==='wifi'&&fields('wifi').ssid.disabled}})}
)JS";

static const char ADMIN_HTML[] PROGMEM =
DEVICE_HEAD R"HTML(<title>User Admin · brain_zero</title></head><body>)HTML"
BRAIN_ZERO_NAV
R"HTML(<main><h1>User Admin</h1>
<section><h2>Remote Console</h2>
<details class="advanced" open><summary>Change password</summary>
<form id="password" autocomplete="off">
<label>Current password<input name="current" type="password" maxlength="64" autocomplete="current-password" required></label>
<label>New password<input name="password" type="password" minlength="12" maxlength="64" autocomplete="new-password" required></label>
<label>Confirm password<input name="confirm" type="password" minlength="12" maxlength="64" autocomplete="new-password" required></label>
<small>Use 12–64 bytes. MQTT has its own broker credentials.</small>
<div class="actions"><button>Change password</button></div>
</form>
<output id="password-message" role="status"></output></details>
<button type="button" id="logout">Sign out</button>
<details class="advanced"><summary>HTTP API token</summary>
<p class="note">For trusted clients of the HTTP API. It is shown once. A new token replaces the previous one.</p>
<form id="token" autocomplete="off">
<label>Current password<input name="current" type="password" maxlength="64" autocomplete="current-password" required></label>
<button>Generate API token</button></form>
<output id="token-value" aria-label="API token" hidden></output><output id="token-message" role="status"></output>
</details>
</section>

<p><a href="/api/device/log">Security log</a></p>
<section>
<details class="advanced"><summary>Erase all data</summary>
<p id="erase-warning" class="note">Erases passwords, Wi-Fi, settings and history. The controller then waits for the setup network on its label.</p>
<form id="erase" autocomplete="off">
<label>Current password<input name="current" type="password" maxlength="64" autocomplete="current-password" required></label>
<button>Erase all data</button></form>
<output id="erase-message" role="status"></output>
</details>
</section></main><script src="/ui/device-forms.js"></script><script>
form('password',async f=>{
  if(f.password.value!==f.confirm.value)throw Error('Passwords do not match');
  await api('/password',{current:f.current.value,password:f.password.value});
  $('password').reset();write('password','Password saved');
});
$('logout').onclick=async()=>{await fetch('/logout',{method:'POST',body:new URLSearchParams()});location.replace('/login')};
form('token',async f=>{
  $('token-value').hidden=true;$('token-value').textContent='';
  const j=await api('/token',{current:f.current.value});
  f.current.value='';$('token-value').textContent=j.token;$('token-value').hidden=false;
  write('token','Copy this token now');
});
form('erase',async f=>{
  if(!confirm($('erase-warning').textContent))return;
  await api('/erase',{current:f.current.value,confirm:'ERASE'});
  f.current.value='';write('erase','Erase started. Reconnect through the setup network on the label.');
});
</script></body></html>)HTML";

static const char DEVICE_HTML[] PROGMEM =
DEVICE_HEAD R"HTML(<title>System · brain_zero</title></head><body>)HTML"
BRAIN_ZERO_NAV
R"HTML(
<main><h1>System</h1>
<a class="config-files" href="/multi"><strong>MultiPlus ESS configuration files</strong><small>Download or upload a .rvsc file</small></a>
<section><h2>Connectivity</h2><h3>Wi-Fi</h3>
<dl><dt>Wi-Fi network</dt><dd dir="auto" data-no-translate><span id="wifi-current">–</span> <a id="unit-link" dir="ltr" hidden></a></dd><dt>IP address</dt><dd dir="ltr" data-no-translate><a id="ip">–</a></dd></dl>
<details class="advanced"><summary>Wi-Fi network (SSID)</summary>
<form id="wifi" autocomplete="off">
<label>Wi-Fi network (SSID)<input name="ssid" maxlength="32" required spellcheck="false" dir="auto"></label>
<label>Wi-Fi password<input name="password" type="password" maxlength="64" autocomplete="new-password"></label>
<small>Leave the password blank to keep it for the current network. Reopen <a href="http://brain-zero.local/settings">brain-zero.local</a> after switching Wi-Fi.</small>
<button id="wifi-test">Test connection</button>
<button type="button" id="wifi-keep" disabled>Save</button>
</form></details>
<div id="wifi-trial" hidden>
<p>Keep this network within 90 seconds, or the previous network will be restored.</p>
<p id="wifi-seconds" role="status"></p>
<button id="wifi-revert">Restore previous network</button>
</div>
<output id="wifi-message" role="status"></output>
<button type="button" id="wifi-forget" hidden>Forget Wi-Fi network</button>
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(<h3>MQTT</h3><p><a href="/settings/mqtt">MQTT and Home Assistant</a></p><h3>Batteries</h3><p><a href="/settings/battery">Bluetooth batteries and charge limits</a></p></section>
)HTML"
#else
R"HTML(<h3>MQTT</h3><p><a href="/settings/mqtt">MQTT and Home Assistant</a></p></section>
)HTML"
#endif
R"HTML(
<section><h2>General</h2>
<p><a href="/firmware">Firmware update</a></p>
<form id="language"><label>Language<select name="code">)HTML"
BRAIN_ZERO_LANGUAGE_OPTIONS
R"HTML(</select></label><button>Save</button></form><output id="language-message" role="status"></output>
<details id="timezone-panel" class="advanced"><summary>Time zone</summary>
<form id="timezone">
<label>Time zone<select name="zone" disabled><option value="">Automatic</option><option id="timezone-saved" value="@saved" disabled hidden>Saved time zone</option></select></label>
<small id="timezone-current" dir="ltr" data-no-translate hidden></small>
<button disabled>Save</button>
</form><output id="timezone-message" role="status"></output></details>
</section><p><a href="/diagnostics">Diagnostics</a></p></main>
<script src="/ui/device-forms.js"></script><script>
'use strict';
let loaded=false, reading=false;
let savedTimeZone={mode:'auto',name:''}, timeZonesReady=false, timeZoneEdited=false;
function browserTimeZone(){
  try{return Intl.DateTimeFormat().resolvedOptions().timeZone||''}
  catch{return ''}
}
function paint(j){
  $('wifi-current').textContent=j.wifi.connected?j.wifi.ssid:tr('Not connected');
  const unitLink=$('unit-link'), ip=$('ip');
  unitLink.hidden=!/^brain-zero-[a-f0-9]{6}$/.test(j.wifi.host || '');
  if(!unitLink.hidden){unitLink.textContent=j.wifi.host+'.local';unitLink.href='http://'+unitLink.textContent+'/'}
  ip.textContent=j.wifi.ip||'–';
  if(j.wifi.connected && /^\d{1,3}(?:\.\d{1,3}){3}$/.test(j.wifi.ip)) ip.href='http://'+j.wifi.ip+'/';
  else ip.removeAttribute('href');
  fields('wifi').ssid.disabled=fields('wifi').password.disabled=$('wifi-test').disabled=j.wifi.testing;
  if(j.wifi.confirmable){fields('wifi').ssid.value=j.wifi.ssid;$('wifi').closest('details').open=true;}
  $('wifi-trial').hidden=!j.wifi.testing;
  $('wifi-keep').disabled=!j.wifi.can_save;
  $('wifi-forget').hidden=!j.wifi.can_forget;
  $('wifi-forget').disabled=j.wifi.testing;
  $('wifi-seconds').textContent=window.bzFormat?.('{seconds} s',{seconds:j.wifi.seconds})??j.wifi.seconds+' s';
  if(j.wifi.notice)write('wifi',j.wifi.notice);
  savedTimeZone={mode:j.time_zone_mode,name:j.time_zone||''};
  paintTimeZone();
  if(!loaded){
    fields('language').code.value=j.language;
    fields('wifi').ssid.value=j.wifi.ssid;
    if(j.time_zone_mode && $('timezone-panel').open)loadTimeZones();
    if(j.time_zone_mode==='auto'&&!j.time_zone){
      const zone=browserTimeZone();
      if(zone)api('/timezone',{zone}).catch(()=>{});
    }
    loaded=true;
  }
}
function paintTimeZone(){
  const select=fields('timezone').zone;
  const usesSavedRule=savedTimeZone.mode==='manual'&&!savedTimeZone.name;
  $('timezone-saved').hidden=!usesSavedRule;
  if(timeZonesReady&&!timeZoneEdited){
    select.value=savedTimeZone.mode==='manual'?savedTimeZone.name||'@saved':'';
    if(usesSavedRule)$('timezone').querySelector('button').disabled=true;
  }
  const current=$('timezone-current');
  current.hidden=select.value!==''||savedTimeZone.mode!=='auto'||!savedTimeZone.name;
  current.textContent=savedTimeZone.name;
}
let loadingZones=false;
$('timezone-panel').addEventListener('toggle',()=>{
  if($('timezone-panel').open && loaded)loadTimeZones();
});
async function loadTimeZones(){
  if(loadingZones || timeZonesReady)return;
  loadingZones=true;
  try{
    const zones=await api('/timezones');
    if(!Array.isArray(zones))throw Error('Request failed');
    const options=document.createDocumentFragment();
    for(const zone of zones){
      const option=document.createElement('option');
      option.value=option.textContent=zone;
      option.setAttribute('data-no-translate','');
      options.append(option);
    }
    const select=fields('timezone').zone;
    select.append(options);
    timeZonesReady=true;
    paintTimeZone();
    select.disabled=false;
    $('timezone').querySelector('button').disabled=select.value==='@saved';
  }catch(e){write('timezone',e.message)}finally{loadingZones=false}
}
async function refresh(){if(reading||document.hidden)return;reading=true;
  try{paint(await api(''))}catch{if(!loaded)write('wifi','Controller unavailable.')}
  finally{reading=false}}
form('wifi',async f=>{
  await api('/wifi',{ssid:f.ssid.value,password:f.password.value});
  f.password.value='';
  write('wifi','Connecting to the new network. Reopen Settings from the new network to keep it.');
  await refresh();
});
async function wifiAction(path){try{await api('/wifi/'+path,{});await refresh()}catch(e){write('wifi',e.message)}}
$('wifi-keep').onclick=()=>wifiAction('keep');
$('wifi-revert').onclick=()=>wifiAction('revert');
$('wifi-forget').onclick=async()=>{
  if(!confirm(tr('Forget the saved Wi-Fi network and reconnect using the QR code on the label?')+'\n'+tr('Restart brain_zero? Local control will pause briefly.')))return;
  $('wifi-forget').disabled=true;
  try{await api('/wifi/forget',{confirm:'FORGET'});fields('wifi').ssid.value=fields('wifi').password.value='';
    $('wifi-forget').hidden=true;write('wifi','Reconnect using the QR code on the label.');}
  catch(e){write('wifi',e.message);await refresh()}
};
form('language',async f=>{await api('/language',{code:f.code.value});location.reload()});
fields('timezone').zone.addEventListener('change',()=>{
  timeZoneEdited=true;
  $('timezone').querySelector('button').disabled=false;
  paintTimeZone();
});
form('timezone',async f=>{
  const selection=f.zone.value;
  if(selection==='@saved')return;
  const mode=selection?'manual':'auto';
  const zone=selection||browserTimeZone();
  const data=zone?{mode,zone}:{mode};
  f.zone.disabled=true;
  try{
    await api('/timezone',data);
    savedTimeZone={mode,name:zone};
    timeZoneEdited=false;
    paintTimeZone();
    write('timezone','Time zone saved');
    await refresh();
  }finally{
    f.zone.disabled=false;
  }
});
refresh();setInterval(refresh,2000);
</script></body></html>)HTML";

// Shared by /login and /setup. 409 means the other page applies now; the reload leads there.
#define CREDENTIAL_SCRIPT \
    "<script>document.querySelector('form').addEventListener('submit',async e=>{" \
    "e.preventDefault();const f=e.target,b=f.querySelector('button'),o=f.querySelector('output');" \
    "const say=s=>{o.textContent=window.bzText?.(s)||s};" \
    "const password=f.elements.password,again=f.elements.confirm;" \
    "if(again&&again.value!==password.value){say('Passwords do not match');again.focus();return}" \
    "o.textContent='';b.disabled=true;" \
    "try{const r=await fetch(f.getAttribute('action')," \
    "{method:'POST',body:new URLSearchParams({password:password.value})});" \
    "if(r.status===409){location.reload();return}" \
    "const j=await r.json();if(!j.ok)throw Error(j.error);" \
    "const next=new URLSearchParams(location.search).get('next')||'';" \
    "location.replace(next.match('^/[a-z][a-z/-]*$')?next:'/')}" \
    "catch(error){say(error.message);password.value='';if(again)again.value='';password.focus()}" \
    "finally{b.disabled=false}});</script>"

static const char SETUP_HTML[] PROGMEM =
DEVICE_HEAD R"HTML(<title>Remote Console · brain_zero</title></head><body>)HTML"
BRAIN_ZERO_LOCALE_SCRIPT
R"HTML(<main><h1>brain_zero</h1><section><h2>Remote Console</h2>
<p>Controls and MQTT stay locked until you set a password.</p>
<p class="note">This connection is not encrypted. Use it only on a private network whose users you trust.</p>
<form id="setup" method="post" action="/setup">
<label>New password<input type="password" name="password" minlength="12" maxlength="64" autocomplete="new-password" required autofocus></label>
<label>Confirm password<input type="password" name="confirm" minlength="12" maxlength="64" autocomplete="new-password" required></label>
<small>Use a password of 12–64 bytes.</small>
<button>Save</button><output id="setup-message" role="alert"></output></form>
</section></main>)HTML"
CREDENTIAL_SCRIPT "</body></html>";

static const char LOGIN_HTML[] PROGMEM =
DEVICE_HEAD R"HTML(<title>Remote Console · brain_zero</title></head><body>)HTML"
BRAIN_ZERO_LOCALE_SCRIPT
R"HTML(<main><h1>brain_zero</h1><section><h2>Remote Console</h2>
<p class="note">This connection is not encrypted. Use it only on a private network whose users you trust.</p>
<form id="login" method="post" action="/login">
<label>Password<input type="password" name="password" maxlength="64" autocomplete="current-password" required autofocus></label>
<button>Sign in</button><output id="login-message" role="alert"></output></form>
</section></main>)HTML"
CREDENTIAL_SCRIPT "</body></html>";
