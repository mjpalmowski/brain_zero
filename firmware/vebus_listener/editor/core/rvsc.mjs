// Browser/Node shared RVSC codec. No Electron, filesystem or transport dependencies.
const encoder = new TextEncoder(), decoder = new TextDecoder('utf-8', { fatal: true });
const MAGIC = encoder.encode('VEConfig setting section file');
export const FLAGS = [0, 1, 60, 61, 82];
// Older native exports can identify the underlying hardware separately from
// the installed firmware. Keep both identities across edits and imports.
const UNIT_FIRMWARE_ALIASES = new Map([
  [2611552,1911552], [2615498,1915498], [2623498,1923498], [2623552,1923552],
  [2627508,1927508], [2629551,1929551], [2629552,1929552], [2699502,1929502],
  [2699508,1929508], [2699552,1929552], [2699562,2629562],
]);
const equal = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);
export function checksum(bytes) {
  let sum = 0;
  for (let i = 0; i < bytes.length; i += 4) {
    let word = 0;
    for (let k = 0; k < 4 && i + k < bytes.length; k++) word |= bytes[i + k] << (8 * k);
    sum = (sum + (word >>> 0)) >>> 0;
  }
  return sum;
}
class Reader {
  constructor(bytes) { this.bytes = bytes; this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength); this.at = 0; }
  take(n) {
    if (!Number.isSafeInteger(n) || n < 0 || this.at + n > this.bytes.length) throw Error('The settings file is truncated.');
    const data = this.bytes.slice(this.at, this.at + n); this.at += n; return data;
  }
  u8() { return this.take(1)[0]; }
  u16() { const at = this.at; this.take(2); return this.view.getUint16(at, true); }
  u32() { const at = this.at; this.take(4); return this.view.getUint32(at, true); }
  i64() {
    const at = this.at; this.take(8); const v = this.view.getBigInt64(at, true);
    if (v < BigInt(Number.MIN_SAFE_INTEGER) || v > BigInt(Number.MAX_SAFE_INTEGER)) throw Error('Invalid authorization timestamp.');
    return Number(v);
  }
  end() { if (this.at !== this.bytes.length) throw Error('Unexpected data in the settings file.'); }
}
export function parse(input) {
  const bytes = Uint8Array.from(input);
  if (bytes.length > 12288) throw Error('This release supports a single-unit .rvsc file up to 12 KB.');
  const reader = new Reader(bytes);
  if (reader.u16() !== MAGIC.length || !equal(reader.take(MAGIC.length), MAGIC)) throw Error('Choose a VE.Bus .rvsc settings file.');
  const sections = [];
  while (reader.at < bytes.length) {
    const start = reader.at, length = reader.u16();
    if (length > 80) throw Error('Invalid section name.');
    const name = decoder.decode(reader.take(length)), next = reader.u32(), payloadAt = reader.at;
    if (next < payloadAt + 4 || next > bytes.length) throw Error('Invalid section boundary.');
    const body = reader.take(next - payloadAt - 4), sum = reader.u32();
    if (checksum(bytes.slice(start, next - 4)) !== sum) throw Error(`The ${name} checksum is invalid. The file is damaged.`);
    sections.push({ name, start, next, payloadAt, body });
  }
  const layout = sections.map(s => s.name).join('|');
  if (!['Mk2vscInfo|BareSettingInfo|BareSettingData','BareSettingInfo|BareSettingData'].includes(layout)) {
    throw Error('Choose a single-inverter RVSC file with one settings schema and one settings data section.');
  }
  const schema = sections.at(-2), unit = sections.at(-1);
  let producer = '';
  if (sections.length === 3) {
    const m = new Reader(sections[0].body); if (m.u32() !== 1) throw Error('Unsupported producer section.');
    producer = decoder.decode(m.take(m.u16())); m.end();
  }
  const s = new Reader(schema.body);
  const schemaVersion = s.u32();
  if (![2,3,4].includes(schemaVersion) || (sections.length === 2 && schemaVersion !== 2)) throw Error('Unsupported settings schema version.');
  const schemaFirmware = s.u32(), model = s.u8();
  if (s.u16() !== 1920) throw Error('Expected 192 setting descriptors.');
  const records = s.take(1920), rawInfo = new DataView(records.buffer);
  if (s.u16() !== 80) throw Error('Invalid flag metadata.');
  const flagAccess = s.take(80);
  if (s.u16() !== 192) throw Error('Invalid setting access metadata.');
  const access = s.take(192), grid = schemaVersion === 2 && s.at === s.bytes.length ? new Uint8Array() : s.take(s.u16()); s.end();
  const u = new Reader(unit.body);
  const unitVersion = u.u32();
  if (unitVersion !== (schemaVersion === 4 ? 3 : 2)) throw Error('Unsupported unit data version.');
  const unitId = u.take(4), unitFirmware = u.u32(), constants = u.take(unitVersion === 3 ? 3 : 1);
  const firmware = schemaFirmware;
  if (unitVersion === 2 ? constants[0] !== 1 : !(constants[0] === 255 && [0,1].includes(constants[1]) && constants[2] === 1)) throw Error('Inconsistent device identity.');
  const versionA = u.take(4);
  const descriptorLength = u.u16();
  if (descriptorLength !== 6 && !(schemaVersion === 2 && descriptorLength === 4)) throw Error('Unsupported firmware descriptor.');
  const alias = UNIT_FIRMWARE_ALIASES.get(firmware);
  if ((unitFirmware !== firmware && unitFirmware !== alias) ||
      ((unitFirmware !== firmware || schemaVersion < 4) && new DataView(versionA.buffer).getUint32(0,true) !== firmware)) throw Error('Inconsistent device identity.');
  const versionB = u.take(descriptorLength), unitInfoAt = unit.payloadAt+u.at, unitInfo = u.take(10), serialLength = u.u16();
  if (serialLength < 1 || serialLength > 15) throw Error('Invalid inverter serial number.');
  const serial = decoder.decode(u.take(serialLength));
  if (!/^[A-Za-z0-9-]+$/.test(serial)) throw Error('Invalid inverter serial number.');
  const authorizationStart = unit.payloadAt + u.at, credentialCount = u.u16();
  if (credentialCount > 7) throw Error('Too many embedded access credentials.');
  for (let i = 0; i < credentialCount; i++) {
    if (u.u16() !== 8) throw Error('Invalid embedded access credential length.');
    u.take(8); // Never exposed through a display model or log.
  }
  const validTime = u.i64(), settingsTime = u.i64(), authorizationEnd = unit.payloadAt + u.at;
  if (u.u16() !== 384) throw Error('Expected 192 setting values.');
  const settingsAt = unit.payloadAt + u.at;
  const settings = Array.from({ length: 192 }, (_, id) => {
    const at = id * 10, descriptor = records.slice(at, at + 10);
    return { id, raw: u.u16(), supported: descriptor.some(v => v !== 0),
      scale: rawInfo.getInt16(at, true), offset: rawInfo.getInt16(at + 2, true),
      default: rawInfo.getUint16(at + 4, true), min: rawInfo.getUint16(at + 6, true),
      max: rawInfo.getUint16(at + 8, true), access: access[id] };
  });
  const assistantRaw = unit.body.slice(u.at), memory = [];
  while (u.at < unit.body.length) {
    const literal = u.take(u.u16());
    if (memory.length + literal.length > 4096) throw Error('Assistant area exceeds supported size.');
    memory.push(...literal);
    if (u.at === unit.body.length && unitVersion === 2) break;
    const marker = u.u8(), fill = u.u16();
    if ((marker !== 255 && fill !== 0) || memory.length + fill > 4096) throw Error('Invalid assistant fill run.');
    for (let i = 0; i < fill; i++) memory.push(255);
  }
  if (!memory.length || memory.length % 64) throw Error('Incomplete assistant records.');
  return { bytes, sections, producer, schemaVersion, unitVersion, schemaFirmware, model, records, flagAccess, grid, unitId, firmware, unitFirmware, unitInfoAt,
    versionA, versionB, unitInfo, serial, credentialCount, validTime, settingsTime, authorizationStart, authorizationEnd, settingsAt, settings,
    assistantRaw, assistants: Uint8Array.from(memory) };
}
export function physical(setting, raw = setting.raw) {
  return setting.scale < 0 ? (raw + setting.offset) / -setting.scale : setting.scale > 0 ? (raw + setting.offset) * setting.scale : raw;
}
export function copyAuthorization(file, source) {
  if (!source.credentialCount) throw Error('The chosen file has no embedded authorization.');
  if (file.serial !== source.serial || file.firmware !== source.firmware || file.unitFirmware !== source.unitFirmware || !equal(file.unitId, source.unitId) || !equal(file.sections.at(-2).body, source.sections.at(-2).body)) throw Error('Authorization must come from a file for the same inverter and settings schema.');
  return replaceAuthorization(file,source.bytes.slice(source.authorizationStart,source.authorizationEnd));
}
// VEConfigure retains both timestamps when it removes the saved credentials.
export function dropExpiredCredentialsOnSave(file, now = Math.floor(Date.now() / 1000)) {
  const twoHours = 2 * 60 * 60;
  if (!file.credentialCount || now - file.validTime < twoHours) return file;

  const timestamps = file.bytes.subarray(file.authorizationEnd - 16, file.authorizationEnd);
  const authorization = new Uint8Array(2 + timestamps.length); // zero credential count
  authorization.set(timestamps, 2);
  return replaceAuthorization(file, authorization);
}
export function replaceAuthorization(file, authorization) {
  const delta = authorization.length - (file.authorizationEnd-file.authorizationStart);
  const out=new Uint8Array(file.bytes.length+delta);out.set(file.bytes.slice(0,file.authorizationStart));out.set(authorization,file.authorizationStart);out.set(file.bytes.slice(file.authorizationEnd),file.authorizationStart+authorization.length);
  const section=file.sections.at(-1),v=new DataView(out.buffer);v.setUint32(section.payloadAt-4,section.next+delta,true);v.setUint32(out.length-4,checksum(out.slice(section.start,out.length-4)),true);
  return parse(out);
}
export function patchRaw(file, changes) {
  const out = file.bytes.slice(), view = new DataView(out.buffer);
  for (const [id, value] of changes) {
    if (!Number.isInteger(id) || id < 0 || id >= 192 || !Number.isInteger(value) || value < 0 || value > 65535) throw Error('Invalid raw setting edit.');
    view.setUint16(file.settingsAt + 2 * id, value, true);
  }
  const section = file.sections.at(-1);
  view.setUint32(section.next - 4, checksum(out.slice(section.start, section.next - 4)), true);
  return out;
}
export function sameConfiguration(a, b) {
  return a.serial === b.serial && a.firmware === b.firmware && a.unitFirmware === b.unitFirmware && equal(a.unitId, b.unitId) &&
    equal(a.unitInfo, b.unitInfo) && equal(a.versionA,b.versionA) && equal(a.versionB,b.versionB) && equal(a.sections.at(-2).body, b.sections.at(-2).body) &&
    a.settings.every((s, i) => s.raw === b.settings[i].raw) && equal(a.assistants, b.assistants);
}
// A disabled inverter can export either its retained bytes or a native empty bank.
export function emptyAssistantBank(memory) {
  const header = [167, 254, 0, 0, 87, 1];
  return memory.every(v => v === 255) ||
    memory.every((v, i) => v === (i < header.length ? header[i] : 255));
}
export function assistantConfigurationChanged(a, b) {
  return a.unitInfo[8] !== b.unitInfo[8] ||
    ((b.unitInfo[8] >> 4) !== 15 && !equal(a.assistants, b.assistants));
}
export function matchesAppliedConfiguration(before, requested, actual) {
  if ((requested.unitInfo[8] >> 4) !== 15) return sameConfiguration(requested, actual);
  if (actual.assistants.length !== before.assistants.length) return false;
  if (!equal(actual.assistants, before.assistants) && !emptyAssistantBank(actual.assistants)) return false;
  return sameConfiguration({...requested, assistants: actual.assistants}, actual);
}
export function difference(a, b) {
  if (a.serial !== b.serial || a.firmware !== b.firmware || a.unitFirmware !== b.unitFirmware) throw Error('The comparison file belongs to a different inverter or firmware.');
  return { settings: a.settings.filter((s, i) => s.raw !== b.settings[i].raw).map(s => ({ id: s.id, from: s.raw, to: b.settings[s.id].raw })),
    assistants: assistantConfigurationChanged(a,b), schema: !equal(a.sections.at(-2).body, b.sections.at(-2).body) };
}
