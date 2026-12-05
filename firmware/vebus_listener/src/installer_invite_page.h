#pragma once
#include "site_nav.h"
static const char INSTALLER_INVITE_PAGE[] PROGMEM =
R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'none'">
<title>Installer Bluetooth · brain_zero</title><style>body{font:1rem/1.5 system-ui;margin:1.5rem auto;max-width:36rem;padding:0 1rem}button{font:inherit;padding:.5rem 1rem}dd{margin:0 0 .6rem;overflow-wrap:anywhere}code{font-size:1rem}canvas{max-width:100%;height:auto;image-rendering:pixelated}@media print{body>*:not(main),main>*:not(#details),#details button,#details details{display:none}}</style></head>
<body><a href="/system">Back to System</a><main><h1>Installer Bluetooth</h1>
<p>Use the same setup QR for Wi-Fi or Bluetooth. Open setup Wi-Fi for three minutes, then scan the code in the brain_zero app.</p>
<button id="pair">Show setup QR</button><p role="status" id="notice"></p>
<section id="details" hidden><h2>brain_zero setup QR</h2>
<canvas id="setup-qr" role="img" aria-label="Setup QR for Wi-Fi and Bluetooth"></canvas>
<p id="ssid"></p><p>In <strong>Set up brain_zero</strong>, tap <strong>Scan setup QR</strong>. Sign in and choose Home Wi-Fi or Installer Bluetooth.</p>
<button type="button" id="print">Print setup QR</button>
<details><summary>Enter setup details manually</summary><p>Setup key: <code id="key"></code></p></details></section>
<p>To pair without the label, tap <strong>Pair nearby controller</strong> in the app and approve the phone here.</p>
)HTML"
BRAIN_ZERO_NEARBY_SCRIPT
R"HTML(</main><script>)HTML"
#include "setup_qr_encoder.inc"
R"HTML(</script><script>
function drawSetupQR(ssid,key){
  const escape=value=>value.replace(/[\\;,:"]/g,c=>'\\'+c);
  const qr=qrcode(0,'M');qr.addData('WIFI:T:WPA;S:'+escape(ssid)+';P:'+escape(key)+';;','Byte');qr.make();
  const canvas=document.querySelector('#setup-qr'),n=qr.getModuleCount(),scale=6,border=4;
  canvas.width=canvas.height=(n+2*border)*scale;
  const ctx=canvas.getContext('2d');ctx.fillStyle='#fff';ctx.fillRect(0,0,canvas.width,canvas.height);
  ctx.fillStyle='#000';for(let y=0;y<n;y++)for(let x=0;x<n;x++)if(qr.isDark(y,x))ctx.fillRect((x+border)*scale,(y+border)*scale,scale,scale);
}
const button=document.querySelector('#pair'),notice=document.querySelector('#notice');
document.querySelector('#print').onclick=()=>window.print();
button.onclick=async()=>{
  button.disabled=true;notice.textContent='Opening setup Wi-Fi…';
  try{
    const response=await fetch('/api/device/installer/invite',{method:'POST',cache:'no-store'});
    const info=await response.json();if(!response.ok)throw Error(info.error||'Could not open setup Wi-Fi.');
    drawSetupQR(info.ssid,info.key);
    document.querySelector('#ssid').textContent=info.ssid;document.querySelector('#key').textContent=info.key;
    document.querySelector('#details').hidden=false;notice.textContent='Scan now. To use the same code later, open setup Wi-Fi again.';
  }catch(e){notice.textContent=e.message||'Reconnect to the controller and try again.'}
  finally{button.disabled=false}
};
</script></body></html>)HTML";
