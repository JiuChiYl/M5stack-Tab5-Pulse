import os from 'node:os';
import { cpuLoad, label, memory, network, packagePower } from './system.js';
import { cards, machinePower, models, wattsFile } from './accelerators.js';

// Slow or unavailable drivers must never hold up USB, HTTP or CPU sampling.
function probe(read, interval) {
  let busy = false, due = 0, latest = null, completed = 0;
  return () => {
    if (!busy && performance.now() >= due) {
      busy = true;
      due = performance.now() + interval;
      read().catch(() => null).then(result => {
        latest = result;
        completed = performance.now();
        busy = false;
        if (result === null) due = completed + 10000;
      });
    }
    return performance.now() - completed < 12000 ? latest : null;
  };
}

export function collector(env = process.env) {
  let last = os.cpus(), seq = 0;
  const net = network(env.NET_IFACE);
  const gpu = probe(() => cards(env.GPU, env.NVIDIA_SMI), 1000);
  const ai = probe(() => models(env), 2000);
  const system = probe(() => machinePower(env), 2000);
  const rapl = packagePower();
  const cpuMeter = env.CPU_POWER_FILE ? probe(() => wattsFile(env.CPU_POWER_FILE), 1000) : null;
  const host = label(env.SERVER_NAME || os.hostname(), 40);
  return {
    async sample() {
      const cpus = os.cpus(), cpuLoadPct = cpuLoad(last, cpus);
      last = cpus;
      const gpus = gpu(), services = ai(), watts = system();
      const [ram, traffic, cpuWatts] = await Promise.all([
        memory(), net.read(), cpuMeter ? cpuMeter() : process.platform === 'linux' ? rapl().catch(() => null) : null
      ]);
      const date = new Date();
      return {
        v: 1, seq: ++seq, ts: date.getTime(), time: date.toTimeString().slice(0, 8),
        host, uptime: Math.floor(os.uptime()), platform: os.type().replace('Windows_NT', 'Windows'),
        cpu: { load: cpuLoadPct, threads: cpus.length, name: label(cpus[0]?.model, 64) },
        ram, net: { ...traffic, iface: label(env.NET_IFACE || 'ALL', 24) },
        power: { system: watts, cpu: cpuWatts },
        gpus: gpus?.slice(0, 16) ?? null, gpuCount: gpus?.length ?? null,
        models: services?.slice(0, 16) ?? null, modelCount: services?.length ?? null
      };
    },
    close: net.close
  };
}
