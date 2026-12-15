import { createServer } from 'node:http';
import { timingSafeEqual } from 'node:crypto';
import { SerialPort, ReadlineParser } from 'serialport';
import { networkInterfaces } from 'node:os';
import { isIPv4 } from 'node:net';

// Explicitly opt in to unauthenticated read-only telemetry on one private subnet.
export function trustedSubnet(host, interfaces = networkInterfaces()) {
  const nic = Object.values(interfaces).flat().find(n => n.address === host && !n.internal);
  const privateIP = ip => isIPv4(ip) && /^(10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.)/.test(ip);
  if (!nic || !privateIP(host) || !isIPv4(nic.netmask) || nic.netmask === '0.0.0.0') {
    throw Error('Trusted LAN mode needs a specific private IPv4 interface.');
  }
  const ip32 = ip => ip.split('.').reduce((a,b) => (a << 8) | Number(b),0);
  const mask = ip32(nic.netmask), subnet = ip32(host) & mask;
  return ip => privateIP(ip) && (ip32(ip) & mask) === subnet;
}

export function encode(frame) {
  const text = JSON.stringify(frame);
  if (Buffer.byteLength(text) > 15360) throw Error('Tab5 frame exceeds 15 KiB');
  return text;
}

export function api(latest, token, allowed) {
  const expected = Buffer.from('Bearer ' + token);
  return createServer((req, res) => {
    res.setHeader('Cache-Control', 'no-store');
    if (req.method !== 'GET' || req.url !== '/v1/status') return res.writeHead(404).end();
    if (allowed && !allowed(req.socket.remoteAddress)) return res.writeHead(403).end();
    const auth = Buffer.from(req.headers.authorization || '');
    if (token && (auth.length !== expected.length || !timingSafeEqual(auth, expected))) {
      return res.writeHead(401).end();
    }
    const snapshot = latest();
    if (!snapshot || Date.now() - snapshot.ts > 5000) return res.writeHead(503).end();
    const body = encode(snapshot);
    res.writeHead(200, { 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(body) });
    res.end(body);
  });
}

export function serialSender(path, log = console.log) {
  let port, pending = false, retry, stopped = false, watchdog;
  let lastAck = 0, previousError = '';
  function report(err) {
    if (previousError !== err.message) log('[USB] ' + err.message);
    previousError = err.message;
  }
  function later() {
    clearTimeout(retry);
    clearTimeout(watchdog);
    if (!stopped) retry = setTimeout(connect, 3000);
  }
  function connect() {
    const device = new SerialPort({ path, baudRate: 115200, autoOpen: false });
    device.on('error', report);
    device.on('close', () => {
      if (port !== device) return;
      port = null;
      log('[USB] ' + path + ' closed');
      later();
    });
    device.pipe(new ReadlineParser()).on('data', line => {
      if (!/^PULSE ACK \d+/.test(line)) return;
      if (!lastAck || Date.now() - lastAck > 5000) log('[USB] Tab5 ' + line.trim());
      lastAck = Date.now();
    });
    device.open(err => {
      if (err) { report(err); return later(); }
      if (stopped) return device.close();
      port = device;
      lastAck = 0;
      pending = false;
      previousError = '';
      log('[USB] ' + path + ' open, waiting for Tab5 ACK');
    });
  }
  connect();
  return {
    send(frame) {
      if (!port?.isOpen || pending) return;
      const current = port;
      pending = true;
      // A reconnect may leave a partial line. The leading newline discards it.
      watchdog = setTimeout(() => { if (current.isOpen) current.close(); }, 4000);
      current.write('\n' + encode(frame) + '\n', err => {
        if (current !== port) return;
        pending = false;
        clearTimeout(watchdog);
        if (err) {
          report(err);
          if (current.isOpen) current.close();
        }
      });
    },
    close() {
      stopped = true;
      clearTimeout(retry);
      clearTimeout(watchdog);
      if (port?.isOpen) port.close();
    }
  };
}
