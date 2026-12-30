R"HTML(<template id="user-admin-template"><main><h1>User Admin</h1>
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
</section></main></template>
<script>
consoleViews.page("/user-admin","User Admin","settings",0,function(scope,fetch,lifetime){
)HTML"
#include "device_forms.inc"
R"HTML(

form('password',async f=>{
  if(f.password.value!==f.confirm.value)throw Error('Passwords do not match');
  await api('/password',{current:f.current.value,password:f.password.value});
  $('password').reset();write('password','Password saved');
});
$('logout').onclick=async()=>{
  if(window.bzEndSession){await window.bzEndSession();return;}
  try{
    const r=await fetch('/login/logout',{method:'POST',body:new URLSearchParams()});
    if(!r.ok)throw Error((await r.json()).error);
    location.replace('/login');
  }catch(error){write('password',error.message)}
};
form('token',async f=>{
  $('token-value').hidden=true;$('token-value').textContent='';
  const j=await api('/token',{current:f.current.value});
  f.current.value='';$('token-value').textContent=j.token;$('token-value').hidden=false;
  write('token','Copy this token now');
});
form('erase',async f=>{
  if(!await window.bzConfirm($('erase-warning').textContent))return;
  await api('/erase',{current:f.current.value,confirm:'ERASE'});
  f.current.value='';write('erase','Erase started. Reconnect through the setup network on the label.');
});
return {async read(signal){
    const response=await fetch('/api/system',{cache:'no-store',signal});
    if(!response.ok)throw Error('Controller unavailable');
    await response.json();
}};
});
</script>)HTML"
