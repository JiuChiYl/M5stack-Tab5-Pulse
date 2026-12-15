// Writes local release files only. Never contacts the repository or the device.
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { inspect } from '../server/src/firmware.js';

const root=fileURLToPath(new URL('../', import.meta.url));
const read=path=>readFile(join(root,path));
const image=await read('firmware/build/tab5_pulse.bin');
const {version,size,sha256}=inspect(image);
const config=(await read('firmware/CMakeLists.txt')).toString('utf8');
if(!/^\d+\.\d+\.\d+([-+][0-9a-zA-Z.-]+)?$/.test(version) ||
   !config.includes('set(PROJECT_VER "'+version+'")')) throw Error('Rebuild the current project first.');
const notes=await read('docs/RELEASE_NOTES.md');
if(!notes.toString().includes('## English') || !notes.toString().includes('## 中文'))
  throw Error('Add both language sections to docs/RELEASE_NOTES.md.');
const tag='v'+version;
const folder=join(root,'update-packages',tag);
const offline=join(folder,'offline');
await mkdir(offline,{recursive:true});
await writeFile(join(folder,'tab5_pulse.bin'),image);
await writeFile(join(folder,'tab5_pulse.bin.sha256'),sha256+'  tab5_pulse.bin\n','ascii');
await writeFile(join(folder,'RELEASE_NOTES.md'),notes);

// Prepare a FAT 8.3 pair for an offline import. Names are content-derived,
// so copying this pair again cannot replace a different normal release.
const stage=join(folder,'offline','TF');
const target=join(stage,'PULSE5','UPDATES');
await mkdir(target,{recursive:true});
const id=sha256.slice(0,8).toUpperCase();
const meta={app:'Tab5Pulse',tag,version,sha256,source:'TF',size};
const bin=id+'.BIN',jsn=id+'.JSN';
await writeFile(join(target,bin),image);
await writeFile(join(target,jsn),JSON.stringify(meta)+'\n');
const zip=join(offline,'Tab5-Pulse-'+tag+'-TF.zip');
const packed=spawnSync('tar.exe',['-a','-cf',zip,'-C',stage,'PULSE5/UPDATES/'+bin,'PULSE5/UPDATES/'+jsn],{stdio:'inherit'});
if(packed.status!==0) throw packed.error || Error('Failed to create offline archive');
console.log(JSON.stringify({version,size,sha256,folder},null,2));
