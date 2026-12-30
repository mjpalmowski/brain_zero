import { REFERENCE } from './reference.mjs';
import { LEGACY_GRID_LABELS_2628459, nativeGridLabel } from './grid-labels.mjs';
import { GRID_PROFILE_CONTROLS } from './grid-scope.mjs';
import {GRID_EDITOR_CONTROLS,gridDefinition,gridControlVisible,readGridControl} from './grid-editor.mjs';
import {legacyGridDefaults} from './grid-legacy-459.mjs';
import {settingsEditorProfile} from './settings-editor-profiles.mjs';

export function profilesForFile(file) {
  if (file.grid.length) return gridProfiles(file.grid, file.firmware);
  if (file.schemaVersion === 2 && file.firmware === 2628459 && settingsEditorProfile(file)) {
    return legacyGridDefaults.map((defaults, code) => ({
      code, defaults, checkBOffset: 0, label: LEGACY_GRID_LABELS_2628459[code],
    }));
  }
  return [];
}

export function gridProfiles(bytes,firmware=null) {
 const b=Uint8Array.from(bytes),v=new DataView(b.buffer),need=(p,n)=>{if(p<0||p+n>b.length)throw Error('Truncated grid descriptor.');};
 need(0,5);if(b[2]!==3||b[4]!==8||!b[3]||b[3]>64)throw Error('Unsupported grid descriptor format.');need(5,b[3]*2);
 const version=firmware&0xffffff;
 const profiles=[];
 for(let code=0;code<b[3];code++){
  const start=v.getUint16(5+2*code,true);need(start,19);if(start<5+b[3]*2)throw Error('Invalid grid profile offset.');
  let at=start+19;const protection=b.slice(start+3,start+11),support=b.slice(start+11,start+19),defaults={};
  for(let bit=1;bit<63;bit++)if(support[bit>>3]&(1<<(bit%8))){need(at,2);defaults[128+bit]=v.getUint16(at,true);at+=2;}
  const overrides=[];for(let i=0;i<256;i++){need(at,1);if(!b[at])break;need(at,3);overrides.push([...b.slice(at,at+3)]);at+=3;if(i===255)throw Error('Unterminated grid overrides.');}
  const runtimeLabel=nativeGridLabel(version,b[3],code);
  profiles.push({code,label:runtimeLabel||REFERENCE.countries.find(c=>c.code===code)?.label?.replace(/^\d+_/,'')||`Profile ${code}`,offset:start,checkBOffset:b[start],metadata:v.getUint16(start+1,true),protection,support,defaults,overrides});
 }
 return profiles;
}

export function legacyGridCaption(file) {
  if (file.schemaVersion === 2 && !file.grid.length && file.firmware === 2628459) {
    return LEGACY_GRID_LABELS_2628459[file.settings[81].raw] ?? null;
  }
  return null;
}

export function gridExportLimits(file, profiles) {
  const code = file.settings[81].raw;
  const label = nativeGridLabel(file.firmware & 0xffffff, profiles.length, code);
  const legacy = legacyGridCaption(file);
  if (!label && !legacy) return null;
  const profile = profiles.find(p => p.code === code);
  const declared = profile?.defaults[169];
  const stored = file.settings[169];
  // Poland includes a default for word 169 but its native grid page exposes
  // neither percentage. Filtering on the stored word alone leaks stale limits.
  const controls = GRID_PROFILE_CONTROLS[code] || [];
  const currentField = controls.some(c => /^MaxIInvSettingEdit(?:_[AB])?$/.test(c));
  const apparentField = controls.some(c => /^MaxApparantPowerSettingEdit(?:_[AB])?$/.test(c));
  function percentage(visible, shift) {
    if (!visible || declared === undefined || ((declared >>> shift) & 255) === 255) return null;
    const byte = (stored.raw >>> shift) & 255;
    return {value: stored.supported && byte !== 255 ? byte / 2 : null};
  }
  return {
    dcFeedIn: code !== 0 && Boolean(file.settings[60].raw & 32),
    current: percentage(currentField, 0),
    apparent: percentage(apparentField, 8),
    fixedAmps: code === 31 && label?.includes('(16A max.)') ? 16 : null,
  };
}
// These profiles route neutral externally. The real GUI sets the inverted
// ground-relay flag when selected and clears it for profiles without bypass.
export const NEUTRAL_BYPASS_PROFILES = [15,16,21,26,27,28,29];
export function gridProfileNotice(code){
 const notices=[];
 if(code===0)notices.push('DC-to-grid feed-in is disabled.');
 if([1,21].includes(code))notices.push('This choice does not comply with a grid standard. Certified external protection may be required before connecting to the grid.');
 if([3,4].includes(code))notices.push('This standard requires external grid protection.');
 if(NEUTRAL_BYPASS_PROFILES.includes(code))notices.push('Select only for the stated neutral-bypass wiring. The ground relay will be disabled.');
 return notices.join(' ');
}
export function gridValue(file,control){
 return readGridControl(file,control);
}
export function currentGridControls(file){
 return GRID_EDITOR_CONTROLS.filter(c=>gridControlVisible(file,c)).map(c=>gridDefinition(file,c));
}
export function gridValidity(code,tag,beforeA,beforeB){
 if(![code,tag,beforeA,beforeB].every(Number.isInteger)||code<0||code>255||tag<0||tag>255||beforeA<0||beforeA>65535||beforeB<0||beforeB>65535)throw Error('Invalid grid validity inputs.');
 let generation=(beforeA+256)&0xff00;
 if(generation===(beforeB&0xff00))generation=(beforeB+256)&0xff00;
 return[generation+code,generation+((code+tag)&255)];
}
