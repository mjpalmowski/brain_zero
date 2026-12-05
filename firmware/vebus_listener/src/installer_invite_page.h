#pragma once
#include "site_nav.h"
static const char INSTALLER_INVITE_PAGE[] PROGMEM =
R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'none'">
<title>Installer Bluetooth · brain_zero</title><style>body{font:1rem/1.5 system-ui;margin:1.5rem auto;max-width:36rem;padding:0 1rem}button{font:inherit;padding:.5rem 1rem}dd{margin:0 0 .6rem;overflow-wrap:anywhere}code{font-size:1rem}</style></head>
<body><a href="/system">Back to System</a><main><h1>Installer Bluetooth</h1>
<p>In the brain_zero app, tap <strong>Pair nearby controller</strong>. Approve the matching number here or on the Dashboard.</p>
)HTML"
BRAIN_ZERO_NEARBY_SCRIPT
R"HTML(<details><summary>Pair using setup Wi-Fi</summary>
<p>Open setup Wi-Fi for three minutes to pair a phone. Your controller will rejoin its usual Wi-Fi.</p>
<button id="pair">Open pairing window</button><p role="status" id="notice"></p>
<section id="details" hidden><p>In the brain_zero app, open <strong>Set up brain_zero</strong>, choose manual entry and enter these details. Sign in and select <strong>Installer Bluetooth</strong>.</p>
<dl><dt>Setup Wi-Fi</dt><dd><code id="ssid"></code></dd><dt>Setup password</dt><dd><code id="key"></code></dd></dl></section>
</details></main><script>
const button=document.querySelector('#pair'),notice=document.querySelector('#notice');
button.onclick=async()=>{
  button.disabled=true;notice.textContent='Opening setup Wi-Fi…';
  try{
    const response=await fetch('/api/device/installer/invite',{method:'POST',cache:'no-store'});
    const info=await response.json();if(!response.ok)throw Error(info.error||'Could not open setup Wi-Fi.');
    document.querySelector('#ssid').textContent=info.ssid;document.querySelector('#key').textContent=info.key;
    document.querySelector('#details').hidden=false;notice.textContent='Setup Wi-Fi is opening. Continue on your phone.';
  }catch(e){notice.textContent=e.message||'Reconnect to the controller and try again.'}
  finally{button.disabled=false}
};
</script></body></html>)HTML";
