import os from 'node:os';
import { readFile, readdir } from 'node:fs/promises';
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';

export const round = value => Math.round(value * 10) / 10;
export function label(value, length = 48) {
  return Array.from(String(value ?? '').replace(/[\x00-\x1f\x7f]/g, ' ').trim()).slice(0, length).join('');
}

export function cpuLoad(before, after) {
  let total = 0, idle = 0;
  for (let i = 0; i < after.length; i++) {
    if (!before[i]) continue;
    for (const key in after[i].times) {
      const diff = after[i].times[key] - before[i].times[key];
      total += diff;
      if (key === 'idle') idle += diff;
    }
  }
  return total > 0 ? round(Math.max(0, Math.min(100, 100 * (1 - idle / total)))) : null;
}

export async function memory() {
  const total = os.totalmem();
  let available = os.freemem();
  if (process.platform === 'linux') {
    const raw = await readFile('/proc/meminfo', 'utf8').catch(() => '');
    const match = raw.match(/^MemAvailable:\s+(\d+)/m);
    if (match) available = Number(match[1]) * 1024;
  }
  return { total: Math.round(total / 1048576), used: Math.round((total - available) / 1048576) };
}

export function networkRate(before, current, seconds, iface) {
  let rx = 0, tx = 0, count = 0;
  for (const [name, pair] of current) {
    if (iface && name !== iface) continue;
    const last = before.get(name);
    if (!last || seconds <= 0 || pair[0] < last[0] || pair[1] < last[1]) continue;
    rx += pair[0] - last[0];
    tx += pair[1] - last[1];
    count++;
  }
  return count ? { rx: Math.round(rx / seconds), tx: Math.round(tx / seconds) } : { rx: null, tx: null };
}

async function linuxCounters() {
  const raw = await readFile('/proc/net/dev', 'utf8');
  const rows = new Map();
  for (const line of raw.trim().split('\n').slice(2)) {
    const [name, data] = line.trim().split(':');
    if (name === 'lo' || !data) continue;
    const fields = data.trim().split(/\s+/);
    rows.set(name, [+fields[0], +fields[8]]);
  }
  return rows;
}

// A persistent .NET reader avoids launching PowerShell for every sample.
const windowsScript = [
  '[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)',
  '$owner = [Diagnostics.Process]::GetProcessById(' + process.pid + ')',
  'while (-not $owner.HasExited) {',
  ' $rows = @{}',
  ' foreach ($nic in [Net.NetworkInformation.NetworkInterface]::GetAllNetworkInterfaces()) {',
  '  if ($nic.OperationalStatus -ne "Up" -or $nic.NetworkInterfaceType -eq "Loopback") { continue }',
  '  try { $s = $nic.GetIPStatistics(); $rows[$nic.Name] = @($s.BytesReceived, $s.BytesSent) } catch {}',
  ' }',
  ' [Console]::WriteLine((ConvertTo-Json -Compress -InputObject $rows))',
  ' Start-Sleep -Milliseconds 1000',
  '}'
].join('\n');

export function network(iface) {
  let child, previous = new Map(), last = 0, rate = { rx: null, tx: null };
  function update(rows) {
    const now = performance.now();
    rate = networkRate(previous, rows, (now - last) / 1000, iface);
    last = now;
    previous = rows;
  }
  function start() {
    child = spawn('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', windowsScript],
      { windowsHide: true, stdio: ['ignore', 'pipe', 'ignore'] });
    child.on('error', () => {});
    child.on('close', () => { child = null; });
    createInterface({ input: child.stdout }).on('line', line => {
      try { update(new Map(Object.entries(JSON.parse(line)))); } catch { /* retry next record */ }
    });
  }
  return {
    async read() {
      if (process.platform === 'linux') update(await linuxCounters().catch(() => new Map()));
      if (process.platform === 'win32' && !child) start();
      return performance.now() - last < 4500 ? rate : { rx: null, tx: null };
    },
    close() { child?.kill(); }
  };
}

export function packagePower(root = '/sys/class/powercap') {
  let previous = new Map();
  return async () => {
    const entries = (await readdir(root)).filter(n => /^(intel|amd)-rapl:\d+$/.test(n));
    let watts = 0, valid = 0;
    const current = new Map();
    for (const name of entries) {
      const dir = root + '/' + name + '/';
      if (!(await readFile(dir + 'name', 'utf8')).startsWith('package-')) continue;
      const energy = Number(await readFile(dir + 'energy_uj', 'utf8'));
      const now = performance.now(), last = previous.get(name);
      current.set(name, { energy, now });
      if (!last) continue;
      let delta = energy - last.energy;
      if (delta < 0) delta += Number(await readFile(dir + 'max_energy_range_uj', 'utf8'));
      watts += delta / ((now - last.now) * 1000);
      valid++;
    }
    previous = current;
    return valid && valid === current.size && watts >= 0 ? round(watts) : null;
  };
}
