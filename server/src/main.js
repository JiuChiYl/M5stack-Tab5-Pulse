import { setTimeout as sleep } from 'node:timers/promises';
import { collector } from './collect.js';
import { api, serialSender, trustedSubnet } from './transport.js';

const env = process.env;
const once = process.argv.includes('--once');
const host = env.HTTP_HOST || '127.0.0.1';
const port = Number(env.HTTP_PORT ?? 8787);
const token = env.TAB5_TOKEN || '';
const allowed = !once && port && env.TRUSTED_LAN === '1' ? trustedSubnet(host) : undefined;
if (!once && port && !allowed && !['127.0.0.1', '::1'].includes(host) && token.length < 16) {
  throw Error('Set TAB5_TOKEN (at least 16 characters) before listening on the LAN.');
}
const monitor = collector(env);
let latest, timer, server, serial, stopped = false;

function close() {
  stopped = true;
  clearTimeout(timer);
  serial?.close();
  monitor.close();
  server?.close();
}

async function tick() {
  const start = performance.now();
  try {
    latest = await monitor.sample();
    serial?.send(latest);
  } catch (error) {
    console.error('[sample]', error.message);
  }
  if (!stopped) timer = setTimeout(tick, Math.max(50, 1000 - (performance.now() - start)));
}

if (once) {
  try {
    await monitor.sample();
    await sleep(2600);
    let snapshot = await monitor.sample();
    // PowerShell can take several seconds to start on a busy Windows host.
    for (let retries = 0; process.platform === 'win32' && snapshot.net.rx == null && retries < 10; retries++) {
      await sleep(1000);
      snapshot = await monitor.sample();
    }
    console.log(JSON.stringify(snapshot, null, 2));
  } finally { close(); }
} else {
  if (port) {
    server = api(() => latest, token, allowed);
    server.on('error', error => {
      console.error('[HTTP]', error.message);
      if (!env.SERIAL_PORT) { process.exitCode = 1; close(); }
    });
    server.listen(port, host, () => console.log('[HTTP] ' + host + ':' + port + '/v1/status'));
  }
  if (env.SERIAL_PORT) serial = serialSender(env.SERIAL_PORT);
  if (!server && !serial) throw Error('Configure SERIAL_PORT or HTTP_PORT.');
  process.once('SIGINT', close);
  process.once('SIGTERM', close);
  await tick();
}
