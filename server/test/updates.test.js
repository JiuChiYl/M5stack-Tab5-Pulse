import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { inspect } from '../src/firmware.js';
import { trustedSubnet, api } from '../src/transport.js';
import { once } from 'node:events';

function image(chip=18, project='tab5_pulse') {
  const body=Buffer.alloc(1024);
  body[0]=0xe9; body.writeUInt16LE(chip,12); body[23]=1;
  body.writeUInt32LE(0xabcd5432,32); body.write('1.5.0',48); body.write(project,80);
  return Buffer.concat([body,createHash('sha256').update(body).digest()]);
}
test('USB preflight permits older versions, rejects wrong chips, projects, archives and corruption',()=>{
  const old=image();
  assert.equal(inspect(old).version,'1.5.0');
  assert.throws(()=>inspect(image(9)));
  assert.throws(()=>inspect(image(18,'unrelated')));
  assert.throws(()=>inspect(Buffer.from('PK')));
  old[301]^=1;
  assert.throws(()=>inspect(old),/SHA-256/);
});
test('IP-only LAN mode limits access to the chosen private subnet',async t=>{
  const interfaces={Ethernet:[{address:'192.168.9.65',netmask:'255.255.255.192',internal:false}]};
  const allow=trustedSubnet('192.168.9.65',interfaces);
  assert.equal(allow('192.168.9.67'),true);
  assert.equal(allow('192.168.9.128'),false);
  assert.equal(allow('192.168.8.66'),false);
  assert.equal(allow('::1'),false);
  assert.throws(()=>trustedSubnet('0.0.0.0',interfaces));
  assert.throws(()=>trustedSubnet('198.51.100.1',interfaces));
  const server=api(()=>({ts:Date.now()}),'',allow).listen(0,'127.0.0.1');
  await once(server,'listening');t.after(()=>server.close());
  const reply=await fetch('http://127.0.0.1:'+server.address().port+'/v1/status');
  assert.equal(reply.status,403);
});
