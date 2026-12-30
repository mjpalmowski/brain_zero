#pragma once
#include <pgmspace.h>
#include "site_nav.h"

static const char SMARTSOLAR_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'none'; form-action 'none'">
<title>SmartSolar · brain_zero</title><link rel="stylesheet" href="/brand/brand.css"><link rel="stylesheet" href="/ui/settings.css">
<style>
body{font:15px/1.5 system-ui,sans-serif;margin:0}main{max-width:860px;margin:auto;padding:18px}h1,h2,p{margin:.4em 0}
h2{font-size:1.15rem}.totals,#slots{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(310px,100%),1fr));gap:14px}
.totals,article{padding:16px;border-radius:14px;border:1px solid #8994a455}.totals{background:#119b8714;margin:18px 0}
strong{display:block;font-variant-numeric:tabular-nums;font-size:1.7rem}dl{display:grid;grid-template-columns:1fr auto;gap:6px}
dd{margin:0;text-align:right;font-variant-numeric:tabular-nums}label{display:block;margin:12px 0}input,button{padding:9px;font:inherit;border-radius:7px;box-sizing:border-box;max-width:100%}
input{display:block;width:100%;margin:5px 0;border:1px solid #8994a4}button,summary{cursor:pointer}summary{font-weight:600}
button{margin:4px 5px 4px 0}small{opacity:.85}output{display:block;margin-top:8px}.remove{background:transparent;color:inherit;border:1px solid #8994a4}
[hidden]{display:none!important}article[data-live=yes]{border-color:#159782}
</style></head><body>)HTML" BRAIN_ZERO_NAV R"HTML(
<main><h1>SmartSolar</h1><p>Monitor up to four MPPTs over Bluetooth. Charging settings stay on each charger.</p>
<div class="totals"><div>Combined PV power<strong id="power">—</strong></div><div>Yield today<strong id="yield">—</strong></div></div>
<p id="note" role="status">Checking chargers…</p>
<details><summary>How to connect a charger</summary>
<p>In VictronConnect, open the charger and go to Settings → Product info. Enable Instant Readout via Bluetooth. Under Instant Readout Details, tap Show. Enter the Bluetooth address and encryption key below on a trusted local network. The console uses local HTTP.</p>
<p>Close the connection in VictronConnect so broadcasts can resume. Enable <a href="/settings/mqtt">MQTT and Home Assistant discovery</a> to see the readings in Home Assistant. Totals require fresh readings from every configured charger.</p></details>
<p><small>Read-only · Data expires after 30 seconds · Refreshes every 5 seconds</small></p>
<div id="slots"></div>
<template id="card"><article><h2></h2><p class="status"></p><strong></strong><dl></dl>
<details><summary>Add charger</summary><form autocomplete="off">
<label>Bluetooth address<input name="address" placeholder="AA:BB:CC:DD:EE:FF" maxlength="17" pattern="([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}" required spellcheck="false" autocapitalize="off"></label>
<label>Instant Readout key<input name="key" type="password" autocomplete="new-password" required minlength="32" maxlength="32" pattern="[a-fA-F0-9]{32}" placeholder="32 hexadecimal characters"></label>
<button type="submit">Save charger</button></form><button type="button" class="remove" hidden>Remove charger</button></details>
<output role="status"></output></article></template></main>
<script>
const byId=id=>document.getElementById(id), endpoint='/api/device/solar';
const number=(n,unit)=>n==null?'—':n+' '+unit;
const fields=[['Yield today','yield_today','kWh'],['Battery voltage','voltage','V'],['Charge current','current','A'],['Load current','load_current','A'],['Charge stage','stage',''],['Error code','error',''],['Signal','rssi','dBm']];
const statuses={waiting:'Waiting for a broadcast',online:'Online',stale:'No recent data',invalid:'Invalid data · check key',key_mismatch:'Check the Instant Readout key'};
const cards=[];
let revision=0,writing=false;
for(let i=1;i<=4;i++){
 const card=byId('card').content.firstElementChild.cloneNode(true);
 byId('slots').append(card);cards.push(card);
 const form=card.querySelector('form'), remove=card.querySelector('.remove');
 card.querySelector('h2').textContent='MPPT '+i;
 card.querySelector('details').hidden=true;
 for(const [title] of fields){
   const dt=document.createElement('dt');dt.textContent=title;
   card.querySelector('dl').append(dt,document.createElement('dd'));
 }
 async function save(clear){
   if(writing)return;
   const out=card.querySelector('output');
   if((clear||!remove.hidden)&&!window.bzConfirm((clear?'Remove':'Replace')+' MPPT '+i+'?'))return;
   writing=true;revision++;out.textContent='Saving…';
   const body=new URLSearchParams({slot:i,action:clear?'remove':'save'});
   if(!clear){body.set('address',form.elements.address.value);body.set('key',form.elements.key.value)}
   form.elements.key.value='';
   try{
     const response=await fetch(endpoint,{method:'POST',body,signal:AbortSignal.timeout(10000)});
     const result=await response.json();
     if(!response.ok||!result.ok)throw Error(result.error||'Unable to save');
     form.reset();card.querySelector('details').open=false;
     out.textContent=clear?'Charger removed.':'Saved. Waiting for a broadcast.';
   }catch(e){out.textContent=e.message}
   finally{writing=false;refresh()}
 }
 form.onsubmit=e=>{e.preventDefault();save(false)};
 remove.onclick=()=>save(true);
}
async function refresh(){
 if(writing)return;
 const rev=++revision;
 let data;
 try{
   const r=await fetch(endpoint,{cache:'no-store',signal:AbortSignal.timeout(4500)});
   if(!r.ok)throw Error();data=await r.json();
 }catch(e){data=null}
 if(rev!==revision)return;
 byId('power').textContent=number(data?.power,'W');
 byId('yield').textContent=number(data?.yield_today,'kWh');
 let count=0,live=0;
 cards.forEach((c,n)=>{
   const r=data?.['mppt'+(n+1)], active=!!r?.configured;
   count+=Number(active);live+=Number(!!r?.online);
   c.dataset.live=r?.online?'yes':'no';
   c.querySelector('h2').textContent='MPPT '+(n+1)+(active?' · '+data.ends[n]:'');
   c.querySelector('.status').textContent=!r?'Unavailable':!active?'Empty slot':statuses[r.status]+(r.age_s==null?'':' · '+r.age_s+' s ago');
   c.querySelector('strong').hidden=c.querySelector('dl').hidden=!active;
   c.querySelector('strong').textContent=number(r?.power,'W');
   c.querySelectorAll('dd').forEach((dd,j)=>dd.textContent=number(r?.[fields[j][1]],fields[j][2]));
   c.querySelector('details').hidden=!r;
   c.querySelector('summary').textContent=active?'Replace or remove':'Add charger';
   c.querySelector('.remove').hidden=!active;
   if(r?.online&&c.querySelector('output').textContent.startsWith('Saved.'))c.querySelector('output').textContent='';
 });
 byId('note').textContent=!data?'Controller unavailable. Retrying…':!count?'Add your first charger below.':
   live+' of '+count+' online'+(data.scanning?'':' · Bluetooth scan paused');
}
refresh();setInterval(refresh,5000);
</script></body></html>)HTML";
