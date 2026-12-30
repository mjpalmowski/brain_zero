// The fingerprint covers BareSettingInfo, including every descriptor, access
// mask and grid record. It identifies a known schema, not an authorization.
const profiles = new Map([
  [2601560, {schema: 0xbe05465d, version: '081d00004210', capacity: 2816, dc: 48, rated: 4500, nominal: 4150}],
  [2611552, {schema: 0xcf3a333e, version: '081d00003f10', capacity: 4096, dc: 24, rated: 3000, nominal: 2500}],
  [2629556, {schema: 0x0b754519, version: '081d00004010', capacity: 2816, dc: 48, rated: 3000, nominal: 2500}],
]);

const crcTable = Uint32Array.from({length:256}, (_,byte) => {
  let value=byte;
  for(let bit=0;bit<8;bit++)value=(value>>>1)^((value&1)?0xedb88320:0);
  return value;
});

export function crc32(bytes) {
  let crc = 0xffffffff;
  for (const byte of bytes) crc = (crc >>> 8) ^ crcTable[(crc ^ byte) & 255];
  return (crc ^ 0xffffffff) >>> 0;
}

export function matchesEditorProfile(file, p) {
  const version = Array.from(file.versionB, byte => byte.toString(16).padStart(2, '0')).join('');
  const standalone = [47, 1, 1, 1, 0, 0, 0, 0, 0, 0];
  if (file.model !== 47 || file.schemaFirmware !== file.firmware ||
      new DataView(file.versionA.buffer, file.versionA.byteOffset, 4).getUint32(0, true) !== file.firmware ||
      version !== p.version || file.assistants.length !== p.capacity ||
      file.unitInfo.some((byte, i) => i === 8 ? ![224, 240].includes(byte) : byte !== standalone[i])) return false;
  const fingerprint = crc32(file.sections.at(-2).body);
  return p.schemas ? p.schemas.includes(fingerprint) : fingerprint === p.schema;
}

export function essEditorProfile(file) {
  const p = profiles.get(file.firmware);
  return p && matchesEditorProfile(file, p) ? p : null;
}
