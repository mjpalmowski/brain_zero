R"JS((()=>{
if(location.protocol!=='http:' || window.dashboardPath)return;
const anchor=document.querySelector('.site-nav')||document.currentScript;
anchor.insertAdjacentHTML(anchor===document.currentScript?'beforebegin':'afterend',`<aside id="nearby-request" hidden aria-live="polite" style="margin:1rem;padding:1rem;border:1px solid currentColor;border-radius:.5rem">
<strong id="nearby-title"></strong><p><span id="nearby-instruction"></span> <strong id="nearby-code"></strong></p>
<button type="button" id="nearby-allow">Approve phone</button> <button type="button" id="nearby-deny">Decline</button>
<p id="nearby-message" role="status"></p></aside>`);
const box=document.getElementById('nearby-request'),allow=document.getElementById('nearby-allow'),deny=document.getElementById('nearby-deny');
const path='/api/device/installer/nearby';let id='',working=false,reading=false,revision=0;
async function refresh(){
 if(document.hidden||working||reading)return;
 reading=true;const ticket=revision;
 try{const r=await fetch(path,{cache:'no-store',signal:AbortSignal.timeout(3500)});
     if(!r.ok)throw Error();const v=await r.json();if(ticket!==revision)return;
     box.hidden=!v.pending;
     if(!v.pending){id='';return}
     if(id!==v.id)document.getElementById('nearby-message').textContent='';
     id=v.id;document.getElementById('nearby-title').textContent=(v.phone==='iPhone'?'iPhone':'Android phone')+' wants to pair';
     const entered=v.step==='enter';
     document.getElementById('nearby-instruction').textContent=entered?'Enter this PIN in the pairing request on your phone.':
       v.step==='approve'?'Approve this phone to see its Bluetooth PIN.':'Match this number with the one in the phone app.';
     document.getElementById('nearby-code').textContent=v.code;
     allow.hidden=deny.hidden=entered;
 }catch{if(ticket===revision){id='';box.hidden=true}}finally{reading=false}
}
async function decide(approved){
 if(working||!id)return;working=true;revision++;allow.disabled=deny.disabled=true;
 try{const r=await fetch(path,{method:'POST',body:new URLSearchParams({id,decision:approved?'approve':'decline'})});
     if(!r.ok)throw Error();id='';box.hidden=true;
 }catch{document.getElementById('nearby-message').textContent='Request expired or controller unavailable.'}
 finally{working=false;allow.disabled=deny.disabled=false;void refresh()}
}
allow.onclick=()=>decide(true);deny.onclick=()=>decide(false);
document.addEventListener('visibilitychange',refresh);setInterval(refresh,3000);void refresh();
})())JS"
