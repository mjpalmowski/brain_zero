import { parse, sameConfiguration, matchesAppliedConfiguration } from './rvsc.mjs';
import { authorizationProblem } from './catalog.mjs';
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
export const DEFAULT_S3_ADDRESS = 'http://brain-zero.local';
export function localAddress(value) {
  const u = new URL(value.includes('://') ? value : 'http://' + value);
  const h = u.hostname.toLowerCase(), parts = h.split('.').map(Number);
  const privateIP = parts.length === 4 && parts.every(n => Number.isInteger(n) && n >= 0 && n <= 255) &&
    (parts[0] === 10 || parts[0] === 127 || (parts[0] === 192 && parts[1] === 168) || (parts[0] === 172 && parts[1] >= 16 && parts[1] <= 31));
  if (!['http:', 'https:'].includes(u.protocol) || u.username || u.password || u.search || u.hash || u.pathname !== '/' ||
      !(h.endsWith('.local') || h === 'localhost' || privateIP)) throw Error(`Enter a local brain_zero address, such as ${DEFAULT_S3_ADDRESS}.`);
  return u.origin;
}
export class S3 {
  constructor(address, { fetchImpl = globalThis.fetch, sleep = delay, interval = 750 } = {}) {
    this.address = localAddress(address); this.fetch = fetchImpl; this.sleep = sleep; this.interval = interval;
  }
  async signIn(password) {
    const response = await this.fetch(this.address + '/login', {
      method: 'POST', body: new URLSearchParams({ password }), redirect: 'error', signal: AbortSignal.timeout(15000)
    });
    const result = await response.json();
    if (!response.ok || !result.ok) throw Error(result.error || 'Console sign-in failed.');
    this.cookie = response.headers.get('set-cookie')?.match(/^bz_session=[^;,\s]+/)?.[0];
  }
  async request(path, options = {}, binary = false, reconnect = false) {
    // The inverter restart can briefly take the local Wi-Fi offline. Only retry
    // reads of an already accepted job. Every modifying request stays single-shot.
    const retry = reconnect && (options.method || 'GET') === 'GET';
    const deadline = Date.now() + 75000;
    let r;
    for (let attempt = 0; ; attempt++) {
      const last = !retry || attempt >= 16 || Date.now() >= deadline;
      try {
        r = await this.fetch(this.address + path, { ...options, headers: { ...options.headers, ...(this.cookie && { Cookie: this.cookie }) }, redirect: 'error', signal: AbortSignal.timeout(15000) });
        if (last || ![502, 503, 504].includes(r.status)) break;
        await r.body?.cancel();
      } catch (error) {
        if (last) throw error;
      }
      await this.sleep(Math.min(5000, (attempt + 1) * 1000));
    }
    if (binary) {
      if (!r.ok) throw Error(`brain_zero could not supply the settings file (${r.status}).`);
      return new Uint8Array(await r.arrayBuffer());
    }
    let j; try { j = await r.json(); } catch { throw Error('The address did not return a brain_zero API response.'); }
    if (!r.ok || j.ok === false) throw Error(j.error || j.message || `brain_zero refused the request (${r.status}).`);
    return j;
  }
  async read(onProgress = () => {}) {
    onProgress({ phase: 'reading', percent: 0, message: 'Reading the inverter configuration…' });
    await this.request('/api/settings/read', { method: 'POST' });
    for (let i = 0; i < 120; i++) {
      const s = await this.request('/api/settings');
      onProgress({ phase: 'reading', percent: s.progress || 0, message: `Reading settings · ${s.progress || 0}%` });
      if (!s.active && s.done) {
        if (s.failed || !s.file) throw Error(s.file_problem || 'The complete configuration could not be read.');
        const bytes = await this.request('/api/settings.rvsc', {}, true), file = parse(bytes);
        if (file.serial !== s.serial || (file.firmware & 0xffffff) !== s.firmware) throw Error('Device identity changed during the read.');
        return { bytes, file };
      }
      await this.sleep(this.interval);
    }
    throw Error('The inverter settings read timed out. No configuration was written.');
  }
  async apply(baseline, draft, onProgress = () => {}) {
    if (!draft.changes.length && !draft.assistants) throw Error('There are no changes to apply.');
    const problem = authorizationProblem(draft); if (problem) throw Error(problem);
    // Match the full fresh configuration, not just the five editable values. Prevents a stale
    // offline file (including an externally edited grid/assistant file) overwriting other changes.
    const live = await this.read(onProgress);
    if (!sameConfiguration(baseline, live.file)) throw Error('The inverter has changed since this file was read. Read it again and review your edits. Nothing was uploaded.');
    const initial = await this.request('/api/upload');
    if (initial.busy || initial.state !== 'empty') throw Error('Another file is loaded on brain_zero. Finish or remove it in the S3 web interface first.');
    const name = `zb-${Date.now()}.rvsc`, body = new FormData();
    body.append('file', new Blob([draft.bytes], { type: 'application/octet-stream' }), name);
    let loaded = false;
    try {
      onProgress({ phase: 'checking', percent: 0, message: 'Checking the reviewed changes with brain_zero…' });
      loaded = true; // A lost preview reply can still leave our file in RAM.
      let preview = await this.request('/api/upload', { method: 'POST', body });
      for(let i=0;preview.check?.done===false&&i<80;i++){
        if(preview.file?.name!==name)throw Error('The uploaded file changed while its comparison was being prepared. Nothing was applied.');
        if(preview.busy)throw Error('brain_zero started another operation. Check its status before continuing.');
        onProgress({phase:'checking',percent:0,message:'brain_zero is preparing the settings comparison…'});
        await this.sleep(this.interval);preview=await this.request('/api/upload');
      }
      if(preview.check?.done===false)throw Error('The settings comparison timed out. Nothing was applied.');
      if(preview.file?.name&&preview.file.name!==name)throw Error('The uploaded file changed before Apply. Nothing was applied.');
      if(preview.busy||preview.state&&preview.state!=='loaded')throw Error('brain_zero started another operation. Check its status before continuing.');
      const expected = draft.changes.map(c => [c.id, c.rawFrom, c.rawTo]).sort((a, b) => a[0] - b[0]);
      if (!preview.check?.ok || !preview.bus?.master || Boolean(preview.check.assistants) !== Boolean(draft.assistants) ||
          Boolean(preview.check.restart) !== Boolean(draft.restart) || Boolean(preview.check.protected) !== Boolean(draft.protected) ||
          JSON.stringify(preview.check.settings) !== JSON.stringify(expected)) throw Error(preview.check?.why || 'The S3 preview differs from the reviewed changes. Nothing was applied.');
      // Exactly one apply request; a transport error must never trigger a second write request.
      await this.request('/api/upload/write', { method: 'POST' });
      for (let i = 0; i < 240; i++) {
        const job = await this.request('/api/upload', {}, false, true);
        if (job.file?.name !== name) throw Error('The active file changed. Check the S3 before continuing.');
        onProgress({ phase: job.state, percent: job.write?.progress || 0, message: job.busy ? 'brain_zero is applying and reading back the settings…' : job.message });
        if (!job.busy) {
          if (job.state !== 'done') throw Error(job.message || 'The S3 could not confirm the changes. Read the inverter before continuing.');
          const bytes = await this.request('/api/settings.rvsc', {}, true, true), file = parse(bytes);
          if (!matchesAppliedConfiguration(live.file, draft.file, file)) throw Error('The final inverter readback does not match the reviewed settings.');
          return { bytes, file, message: job.message };
        }
        await this.sleep(this.interval);
      }
      throw Error('Verification timed out. The S3 may still be working; check its status before another action.');
    } finally {
      if (loaded) {
        try {
          const job = await this.request('/api/upload');
          if (!job.busy && job.file?.name === name) await this.request('/api/upload/clear', { method: 'POST' });
        } catch { /* Never interrupt an in-flight S3 job to clear a file. */ }
      }
    }
  }
}
