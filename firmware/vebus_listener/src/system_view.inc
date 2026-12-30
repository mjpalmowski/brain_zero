R"HTML(<template id="system-template">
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
<h3>VictronConnect</h3>
<p>Show brain_zero in the Local list on your trusted Wi-Fi network. Remote Console opens the password-protected brain_zero editor. No VRM account is needed.</p>
<button id="vc-discovery" type="button" disabled>Wi-Fi discovery</button>
<output id="vc-message" role="status"></output>
<p><a href="/configure">Inverter settings</a></p>
<h3>MQTT</h3><p><a href="/settings/mqtt">MQTT and Home Assistant</a></p></section>
)HTML"
#ifdef BRAIN_ZERO_BLE
R"HTML(<section><h2>BLE BMS settings</h2>
<p><a href="/settings/battery">Bluetooth batteries and charge limits</a></p></section>
<section><h2>SmartSolar</h2><p><a href="/settings/solar">SmartSolar MPPT · Bluetooth</a></p></section>
)HTML"
#endif
R"HTML(
<section><h2>General</h2>
<p><a href="/firmware">Firmware update</a></p>
)HTML"
#ifdef BRAIN_ZERO_INSTALLER
R"HTML(<p><a href="/installer">Installer Bluetooth</a></p>)HTML"
#endif
R"HTML(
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
</template>
<script>
consoleViews.page("/system","System","settings",2000,function(scope,fetch,lifetime){
)HTML"
#include "device_forms.inc"
R"HTML(

'use strict';
let loaded=false, reading=false;
let savedTimeZone={mode:'auto',name:''}, timeZonesReady=false, timeZoneEdited=false;
function browserTimeZone(){
  try{return Intl.DateTimeFormat().resolvedOptions().timeZone||''}
  catch{return ''}
}
let vcEnabled=false,vcSaving=false;
$('vc-discovery').onclick=async()=>{
  if(vcSaving)return;
  const next=!vcEnabled;
  vcSaving=true;$('vc-discovery').disabled=true;
  try{
    await api('/victronconnect',{enabled:next?'1':'0'});
    write('vc',next?'Discovery enabled. Refresh Local in VictronConnect.':'Discovery disabled.');
  }catch(e){write('vc',e.message)}
  finally{vcSaving=false;await refresh()}
};
function paint(j){
  vcEnabled=!!j.victronconnect;
  $('vc-discovery').textContent=tr(vcEnabled?'Disable Wi-Fi discovery':'Enable Wi-Fi discovery');
  $('vc-discovery').disabled=vcSaving||j.setup_mode||j.wifi.testing||!j.wifi.connected;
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
async function refresh(signal){if(reading||document.hidden)return false;reading=true;
  try{const data=await api('',undefined,signal);if(signal?.aborted)return false;paint(data);return true}catch{write('wifi','Controller unavailable.');return false}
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
  if(!await window.bzConfirm(tr('Forget the saved Wi-Fi network and reconnect using the QR code on the label?')+'\n'+tr('Restart brain_zero? Local control will pause briefly.')))return;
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
return {async read(signal){if(!await refresh(signal))throw Error('Controller unavailable')}};

});
</script>)HTML"
