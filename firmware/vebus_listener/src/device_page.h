#pragma once
#include <pgmspace.h>
#include "site_nav.h"
#ifdef BRAIN_ZERO_BLE
#include "language_assets_ble.h"
#else
#include "language_assets.h"
#endif

#define DEVICE_HEAD R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">)HTML" R"HTML(<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'none'; form-action 'self'">)HTML" R"HTML(<link rel="stylesheet" href="/brand/brand.css"><link rel="icon" href="/brand/brain-zero-icon.svg">)HTML" R"HTML(<link rel="stylesheet" href="/ui/settings.css">)HTML"

static const char DEVICE_CSS[] PROGMEM =
#include "settings_style.inc"
;
static const char DEVICE_FORMS_JS[] PROGMEM =
"const scope=document;"
#include "device_forms.inc"
;
#define CREDENTIAL_SCRIPT \
    "<script>document.querySelector('form').addEventListener('submit',async e=>{" \
    "e.preventDefault();const f=e.target,b=f.querySelector('button'),o=f.querySelector('output');" \
    "const say=s=>{o.textContent=window.bzText?.(s)||s};" \
    "const password=f.elements.password,again=f.elements.confirm;" \
    "if(again&&again.value!==password.value){say('Passwords do not match');again.focus();return}" \
    "o.textContent='';b.disabled=true;" \
    "try{const body=new URLSearchParams({password:password.value});" \
    "if(f.elements.remember?.checked)body.set('remember','1');" \
    "const r=await fetch(f.getAttribute('action'),{method:'POST',body});" \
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
<label class="remember"><input type="checkbox" name="remember" value="1" autocomplete="off"> <span>Remember this device for 30 days</span></label>
<button>Sign in</button><output id="login-message" role="alert"></output></form>
</section></main>)HTML"
CREDENTIAL_SCRIPT "</body></html>";
