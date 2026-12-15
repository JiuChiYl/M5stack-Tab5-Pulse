import { SerialPort, ReadlineParser } from 'serialport';
import { readFile } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { once } from 'node:events';
import { pathToFileURL } from 'node:url';
const sha = data => createHash('sha256').update(data).digest();
export function inspect(image) {
  if (image.length < 512 || image.length > 0x5e0000 || image[0] !== 0xe9 ||
      image.readUInt16LE(12) !== 18 || image[23] !== 1 || image.readUInt32LE(32) !== 0xabcd5432 ||
      image.toString('ascii',80,112).split('\0')[0] !== 'tab5_pulse') {
    throw Error('Expected the standalone Tab5 Pulse P4 application binary. Do not send a ZIP or a merged image.');
  }
  if (!sha(image.subarray(0,-32)).equals(image.subarray(-32))) throw Error('Invalid embedded SHA-256.');
  return {version:image.toString('utf8',48,80).split('\0')[0],size:image.length,sha256:sha(image).toString('hex')};
}
export async function transfer(path, image) {
  const info=inspect(image);
  console.log('Tab5 Pulse',info.version,info.size,'bytes',info.sha256);
  const port=new SerialPort({path,baudRate:115200,autoOpen:false});
  const lines=port.pipe(new ReadlineParser());
  let pending;
  function fail(error) { if (pending) pending(error); }
  port.on('error',fail);
  port.on('close',()=>fail(Error('USB disconnected.')));
  lines.on('data',line=>{
    if (!pending || !line.startsWith('PULSE FW ')) return;
    const result=line.slice(9).trim();
    if (result!=='VERIFY') pending(null,result);
  });
  const send=(message, expected, ms=15000)=>new Promise((resolve,reject)=>{
    let timeout;
    const done=(err,line)=>{
      if(pending!==done) return;
      clearTimeout(timeout);pending=null;
      if(err) reject(err);
      else if(line!==expected) reject(Error('Tab5 replied '+line+'. Check the TF card and update screen.'));
      else resolve();
    };
    pending=done;
    timeout=setTimeout(()=>done(Error('No Tab5 firmware response. Check the serial port and installed firmware.')),ms);
    port.write('\n'+JSON.stringify(message)+'\n',err=>{if(err) done(err);});
  });
  try {
    const ready=once(port,'open');
    port.open();
    await ready;
    await send({cmd:'fw-begin',...info},'NEXT 0');
    let last=-1;
    for(let offset=0;offset<image.length;offset+=6144) {
      const chunk=image.subarray(offset,offset+6144);
      await send({cmd:'fw-data',offset,data:chunk.toString('base64')},'NEXT '+(offset+chunk.length));
      const percent=Math.floor((offset+chunk.length)*10/image.length);
      if(percent!==last) console.log((last=percent)*10+'%');
    }
    await send({cmd:'fw-end'},'READY',60000);
    console.log('Verified on TF card. Confirm installation or cancel on the Tab5.');
  } finally {
    if(port.isOpen) await new Promise(resolve=>port.close(resolve));
  }
}
if(process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href) {
  if(!process.argv[2]) throw Error('Usage: node src/firmware.js tab5_pulse.bin COM10');
  await transfer(process.argv[3] || process.env.SERIAL_PORT || 'COM10',await readFile(process.argv[2]));
}
