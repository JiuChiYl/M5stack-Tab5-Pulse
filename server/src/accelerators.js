import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { readFile } from 'node:fs/promises';
import { label, round } from './system.js';

const run = promisify(execFile);
async function command(file, args) {
  const { stdout } = await run(file, args, { timeout: 2000, windowsHide: true, maxBuffer: 256 * 1024 });
  return stdout;
}
function num(raw) {
  if (raw == null || String(raw).trim() === '') return null;
  const value = Number(raw);
  return Number.isFinite(value) && value >= 0 ? round(value) : null;
}
export function parseNvidia(text) {
  return text.trim().split(/\r?\n/).flatMap(line => {
    const fields = line.split(',').map(v => v.trim());
    if (fields.length !== 7 || !/^\d+$/.test(fields[0])) return [];
    const [id, name, util, used, total, temp, watts] = fields;
    return [{ id: +id, name: label(name), util: num(util), used: num(used),
      total: num(total), temp: num(temp), watts: num(watts) }];
  });
}

export function parseRocm(text) {
  const cards = JSON.parse(text);
  return Object.entries(cards).filter(([key]) => /^card\d+$/.test(key)).map(([key, data]) => {
    const get = regex => Object.entries(data).find(([k]) => regex.test(k))?.[1];
    const mib = regex => {
      const bytes = num(get(regex));
      return bytes == null ? null : Math.round(bytes / 1048576);
    };
    return {
      id: Number(key.slice(4)), name: label(data['Card series'] || data['Card model'] || 'AMD ' + key),
      util: num(get(/^GPU use/i)), used: mib(/^VRAM Total Used Memory/i),
      total: mib(/^VRAM Total Memory/i), temp: num(get(/^Temperature.*(edge|junction)/i)),
      watts: num(get(/(average|current).*power.*\(W\)/i))
    };
  });
}

export async function cards(mode = 'auto', smi = '') {
  if (mode === 'auto' || mode === 'nvidia') {
    try {
      const rows = parseNvidia(await command(smi || 'nvidia-smi', [
        '--query-gpu=index,name,utilization.gpu,memory.used,memory.total,temperature.gpu,power.draw',
        '--format=csv,noheader,nounits'
      ]));
      if (rows.length || mode === 'nvidia') return rows;
    } catch { if (mode === 'nvidia') return null; }
  }
  if (mode === 'auto' || mode === 'amd') {
    try {
      return parseRocm(await command('rocm-smi', [
        '--showproductname', '--showuse', '--showmeminfo', 'vram', '--showtemp', '--showpower', '--json'
      ]));
    } catch { return null; }
  }
  return null;
}

export async function wattsFile(path) {
  // UTF-8 and Windows PowerShell's default UTF-16LE text output.
  const bytes = await readFile(path);
  const raw = bytes.toString(bytes[0] === 255 && bytes[1] === 254 ? 'utf16le' : 'utf8').trim();
  return /^\d+(\.\d+)?$/.test(raw) ? num(raw) : null;
}
export async function machinePower(env) {
  if (env.POWER_FILE) return wattsFile(env.POWER_FILE);
  if (env.IPMI === '1') {
    const text = await command('ipmitool', ['dcmi', 'power', 'reading']);
    return num(text.match(/Instantaneous power reading:\s*([\d.]+)\s*Watts/i)?.[1]);
  }
  return null;
}

async function get(base, path, token) {
  const response = await fetch(base.replace(/\/+$/, '') + path, {
    signal: AbortSignal.timeout(1500), redirect: 'error',
    headers: token ? { Authorization: 'Bearer ' + token } : {}
  });
  if (!response.ok) { await response.body?.cancel(); throw Error('model service unavailable'); }
  return response;
}

export function parseOllama(body) {
  return body.models.filter(m => m.name || m.model).map(m => ({
    name: label(m.name || m.model, 72), source: 'Ollama', state: 'loaded',
    vram: num(m.size_vram) == null ? null : Math.round(m.size_vram / 1048576)
  }));
}

export function parseVllm(text) {
  const totals = new Map();
  for (const line of text.split('\n')) {
    const match = line.match(/^vllm:num_requests_running\{(.*)\}\s+(\S+)/);
    const name = match?.[1].match(/\bmodel_name="([^"]+)"/)?.[1];
    if (name && num(match[2]) !== null) totals.set(name, (totals.get(name) || 0) + Number(match[2]));
  }
  return [...totals].map(([name, requests]) => ({
    name: label(name, 72), source: 'vLLM', state: requests > 0 ? 'running' : 'idle', requests
  }));
}

async function vllm(base, token) {
  const rows = await get(base, '/metrics', token).then(r => r.text()).then(parseVllm).catch(() => []);
  if (rows.length) return rows;
  const body = await (await get(base, '/v1/models', token)).json();
  return body.data.filter(m => m.id).map(m => ({
    name: label(m.id, 72), source: 'vLLM', state: 'served'
  }));
}

export async function models(env) {
  const ollama = env.OLLAMA_URL ?? 'http://127.0.0.1:11434';
  const tasks = [];
  if (ollama) tasks.push(get(ollama, '/api/ps', env.OLLAMA_KEY).then(r => r.json()).then(parseOllama));
  // Query only explicitly configured vLLM servers. A generic /v1/models can be a catalog.
  for (const url of (env.VLLM_URL || '').split(',').map(s => s.trim()).filter(Boolean)) {
    tasks.push(vllm(url, env.VLLM_KEY));
  }
  const results = await Promise.allSettled(tasks);
  const items = results.filter(r => r.status === 'fulfilled');
  if (!items.length) return null;
  return items.flatMap(r => r.value).sort((a, b) => (b.requests ?? 0) - (a.requests ?? 0));
}
