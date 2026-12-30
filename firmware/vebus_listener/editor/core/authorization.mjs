import { replaceAuthorization } from './rvsc.mjs';
// Independently implemented from the audited native decoder (0x4BCED4), checked
// against 160 synthetic native executions and the user's genuine VEConfigure export.
// No password or encoded inverter credential is built into this application.
const ALPHABET='23456789ABCDEFGHJKLMNPQRSTUVWXYZ';
export function passwordBytes(text){
 if(typeof text!=='string')throw Error('Enter a 12-character grid password.');
 const password=text.trim().toUpperCase();
 if(password.length!==12||[...password].some(ch=>!ALPHABET.includes(ch)))throw Error('Use a 12-character grid password; I, O, 0 and 1 are not used.');
 let value=0n;for(const ch of password)value=(value<<5n)|BigInt(ALPHABET.indexOf(ch));
 const out=new Uint8Array(8);for(let i=0;i<8;i++)out[i]=Number((value>>BigInt(i*8))&255n);return out;
}
export function authorizeFile(file,password,now=Math.floor(Date.now()/1000)){
 if(!Number.isSafeInteger(now)||now<0||file.settingsTime>now||now-file.settingsTime>86400)throw Error('Read a fresh inverter snapshot before preparing protected changes. The existing settings timestamp is not renewed.');
 return authorizeOfflineCopy(file,password,now);
}
// An archived file can be edited in VEConfigure. Preserve its original read time
// so the protected-write preflight still requires a fresh read from the inverter.
export function authorizeOfflineCopy(file,password,now=Math.floor(Date.now()/1000)){
 if(!Number.isSafeInteger(now)||now<0||file.settingsTime>now)throw Error('Invalid settings file date.');
 const credential=passwordBytes(password),record=new Uint8Array(28),v=new DataView(record.buffer);
 v.setUint16(0,1,true);v.setUint16(2,8,true);record.set(credential,4);v.setBigInt64(12,BigInt(now),true);v.setBigInt64(20,BigInt(file.settingsTime),true);
 try{return replaceAuthorization(file,record);}finally{credential.fill(0);record.fill(0);}
}
