// Exercise the actual parent panel and wire client with an in-memory GATT peer.
import assert from 'node:assert/strict';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
import {setTimeout as delay} from 'node:timers/promises';
const app=process.argv[2];
if(!app)throw Error('Pass the mobile app directory.');
const {dashboardPanel}=await import(pathToFileURL(path.resolve(app,'src/dashboard-panel.mjs')));
let onMessage;
globalThis.window={
  addEventListener(type,handler){if(type==='message')onMessage=handler;},
  removeEventListener(){}
};
globalThis.document={createElement(name){
  assert.equal(name,'iframe');
  return {contentWindow:{postMessage(){}},setAttribute(){},remove(){}};
}};
let frame;
const container={replaceChildren(next){frame=next;}};
let group;
const groups=[];
const panel=dashboardPanel(container,{session:()=>123,mtu:async()=>185,write:async packet=>{
  const op=packet.getUint8(0);
  if(op===32){group=packet.getUint8(9);groups.push(group);}
  const data=group===20?Uint8Array.from([0xbf,0x68,...Buffer.from('language'),0x62,101,110,0xff]):
    Uint8Array.from([0xbf,0x62,111,107,0xf5,0xff]);
  const reply=new DataView(new ArrayBuffer(op===35?8+data.length:12));
  reply.setUint8(0,op);reply.setUint32(1,packet.getUint32(1,true),true);
  if(op===34){reply.setUint16(8,data.length,true);reply.setUint16(10,200,true);}
  if(op===35)new Uint8Array(reply.buffer,8).set(data);
  panel.receive(reply);
}});
function message(data){return onMessage({source:frame.contentWindow,origin:'null',data:{kind:'bz-dashboard',ticket:1,...data}});}
try{
  panel.update(true);
  for(let i=0;i<100&&!frame;i++)await delay(1);
  assert.match(frame.src,/page=%2F&lang=en$/);
  await message({action:'navigate',path:'/system'});
  assert.match(frame.src,/page=%2Fsystem&lang=en$/);
  await message({action:'model',id:18,edit:true,values:[[1,'de']]});
  assert.match(frame.src,/page=%2Fsystem&lang=de$/);
  assert.deepEqual(groups,[20,18]);
  console.log('Confirmed the active System page reopened in the saved language.');
}finally{panel.close();}
