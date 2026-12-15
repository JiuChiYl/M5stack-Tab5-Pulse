import test from 'node:test';
import assert from 'node:assert/strict';
import { parseNvidia, parseRocm, parseVllm, parseOllama, models, machinePower } from '../src/accelerators.js';
import { api, encode } from '../src/transport.js';
import { networkRate, cpuLoad, label } from '../src/system.js';
import { createServer } from 'node:http';
import { once } from 'node:events';
import { mkdtemp, writeFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

test('Windows power input accepts decimal watts and BOMs, rejects bad readings', async t => {
  const dir = await mkdtemp(join(tmpdir(), 'pulse-test-'));
  t.after(() => rm(dir, { recursive:true, force:true }));
  const POWER_FILE = join(dir, 'meter.txt');
  for (const [raw, encoding, expected] of [
    ['\uFEFF83.25\r\n','utf16le',83.3], ['\uFEFF0\n','utf8',0], ['450.7','utf8',450.7],
    ['-2','utf8',null], ['n/a','utf8',null], ['','utf8',null]
  ]) {
    await writeFile(POWER_FILE, raw, encoding);
    assert.equal(await machinePower({ POWER_FILE }), expected);
  }
});

test('CPU delta and network reset/selection', () => {
  const counter = (user, idle) => [{ times: { user, idle } }];
  assert.equal(cpuLoad(counter(100, 0), counter(125, 75)), 25);
  assert.equal(cpuLoad([], []), null);
  const start = new Map([['eth0',[100,0]], ['eth1',[80,30]]]);
  const end = new Map([['eth0',[300,120]], ['eth1',[70,50]], ['eth2',[1e9,1e9]]]);
  assert.deepEqual(networkRate(start, end, 2), { rx:100, tx:60 });
  assert.deepEqual(networkRate(start, end, 2, 'eth1'), { rx:null, tx:null });
});

test('GPU parsing preserves unavailable fields and zero load', () => {
  const rows = parseNvidia('0, NVIDIA A100, 89, 11200, 40200, 64, 241.36\n1, NVIDIA A100, 0, 0, 40200, N/A, [N/A]');
  assert.equal(rows.length, 2);
  assert.equal(rows[0].watts, 241.4);
  assert.equal(rows[1].watts, null);
  assert.equal(rows[1].util, 0);
  const [amd] = parseRocm('{"card2":{"GPU use (%)":"5","VRAM Total Memory (B)":"33554432","VRAM Total Used Memory (B)":"1048576","Average Graphics Package Power (W)":"72"}}');
  assert.equal(amd.total, 32);
  assert.equal(amd.used, 1);
  assert.equal(amd.watts, 72);
});

test('vLLM sums engines, distinguishes idle from active and Ollama residency', () => {
  const rows = parseVllm('vllm:num_requests_running{model_name="A",engine="0"} 1.0\nvllm:num_requests_running{model_name="B"} 0\nvllm:num_requests_running{engine="1",model_name="A"} 2');
  assert.equal(rows[0].requests, 3);
  assert.equal(rows[1].state, 'idle');
  assert.equal(parseOllama({ models:[{ name:'a', size_vram: 1048576 }] })[0].state, 'loaded');
});

test('HTTP access control, expiration, and serial framing', async t => {
  let data = { v:1, seq:1, ts:Date.now(), host:'中文\nhost' };
  const server = api(() => data, 'test-only');
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  t.after(() => server.close());
  const url = 'http://127.0.0.1:' + server.address().port + '/v1/status';
  assert.equal((await fetch(url)).status, 401);
  const headers = { Authorization:'Bearer test-only' };
  const body = await (await fetch(url, { headers })).text();
  assert.equal(body, encode(data));
  assert.equal(body.split('\n').length, 1);
  data.ts -= 6000;
  assert.equal((await fetch(url, { headers })).status, 503);
  assert.throws(() => encode({ s:'中'.repeat(6000) }));
});

test('model collector combines endpoints and does not fabricate missing measurements', async t => {
  const server = createServer((req, res) => {
    if (req.url === '/api/ps') return res.end('{"models":[{"name":"llama"}]}');
    if (req.url === '/metrics') return res.end('vllm:num_requests_running{model_name="Qwen"} 2');
    res.writeHead(404).end();
  }).listen(0, '127.0.0.1');
  await once(server, 'listening');
  t.after(() => server.close());
  const url = 'http://127.0.0.1:' + server.address().port;
  const services = await models({ OLLAMA_URL:url, VLLM_URL:url });
  assert.deepEqual(services.map(m => m.state), ['running','loaded']);
  assert.equal(await models({ OLLAMA_URL:'' }), null);
  assert.equal(await machinePower({}), null);
  assert.equal(label('A\nB\tC'), 'A B C');
});
