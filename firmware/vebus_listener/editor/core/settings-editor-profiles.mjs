import {matchesEditorProfile} from './ess-editor-profiles.mjs';

const fields = new Set([
  'input_current', 'remote_input', 'dynamic_limiter', 'external_sensor', 'system_frequency',
  'charger_enabled', 'charge_current', 'absorption_voltage', 'float_voltage', 'charge_curve',
  'absorption_time', 'repeated_absorption', 'repeat_interval', 'storage', 'bulk_protection',
  'weak_ac', 'lithium', 'tubular_plate', 'vebus_bms', 'temperature_compensation',
  'temperature_stop', 'disable_vsense', 'renewable_priority', 'priority_voltage',
  'output_voltage', 'power_assist', 'boost_factor', 'aes_enabled', 'aes_type',
  'aes_start', 'aes_hysteresis', 'dc_shutdown', 'dc_restart', 'dc_prealarm',
  'soc_shutdown', 'soc_restart', 'capacity', 'bulk_soc', 'charge_efficiency',
]);

// Exact BareSettingInfo fingerprints for the supported single-unit exports.
// Some revisions exist in both the older saved-file and current remote layout.
function profile(version, capacity, inputLimit, ...schemas) {
  return {version, capacity, inputLimit, schemas};
}

const profiles = new Map([
  [2601560, profile('081d00004210', 2816, 32, 0xbe05465d)],
  [2611552, profile('081d00003f10', 4096, 32, 0x8029e5b6, 0xcf3a333e)],
  [2615498, profile('081d00003b10', 4096, 50, 0x820145dc)],
  [2623498, profile('081d00003b10', 4096, 50, 0x8c4e3130, 0x47100f5c)],
  [2623552, profile('081d00003f10', 4096, 50, 0x544696df)],
  [2623556, profile('081d00004010', 2816, 50, 0x59493e33)],
  [2623558, profile('081d00004110', 2816, 50, 0x27a1fdaa)],
  [2623570, profile('081d00004310', 2816, 50, 0x4b38fe07)],
  [2627508, profile('081d00003c10', 4096, 100, 0x5151951c)],
  [2628459, profile('080d0000', 4096, 32, 0x3861bf1d)],
  [2629551, profile('081d00003f10', 4096, 32, 0xf9b5a617, 0xb6a6709f)],
  [2629552, profile('081d00003f10', 4096, 32, 0x9858fb4e)],
  [2629556, profile('081d00004010', 2816, 32, 0x0b754519)],
  [2629558, profile('081d00004110', 2816, 32, 0xd112e9c1)],
  [2699502, profile('081d00003b10', 4096, 32, 0x23e0abec)],
  [2699508, profile('081d00003c10', 4096, 32, 0x979cc814)],
  [2699552, profile('081d00003f10', 4096, 32, 0x26ad43a1, 0x69be9529)],
  [2699562, profile('081d00004310', 2816, 32, 0x496ae83a)],
]);

// The ordinary General-tab frequency selector leaves the country profile
// and its parameters intact on these additional firmware/profile pairs.
// Other national profiles retain the existing 50 Hz restriction.
const frequencyGrid = new Map([
  [2601560,5], [2611552,5], [2615498,5], [2623552,9], [2623556,22],
  [2623558,9], [2628459,5], [2629551,5], [2629552,5], [2629556,5],
  [2629558,5], [2699502,5], [2699508,17], [2699552,5], [2699562,5],
]);

export function allows60Hz(file) {
  const grid=file.settings[81].raw;
  return [0,1,2,31].includes(grid) ||
    (frequencyGrid.get(file.firmware)===grid && qualifiedSetting(file,'system_frequency'));
}

export function internalInputLimit(file) {
  return profiles.get(file.firmware)?.inputLimit ?? 50;
}

export function settingsEditorProfile(file) {
  const profile = profiles.get(file.firmware);
  return profile && matchesEditorProfile(file, profile) ? profile : null;
}

export function qualifiedSetting(file, key) {
  return fields.has(key) && Boolean(settingsEditorProfile(file));
}
