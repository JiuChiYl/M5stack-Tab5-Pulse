// A device-side diagnostic using only test samples. Run with the sender stopped.
import { SerialPort, ReadlineParser } from 'serialport';
import { once } from 'node:events';
import { setTimeout as delay } from 'node:timers/promises';
const path = process.env.SERIAL_PORT;
if (!path) throw Error('Please select the Tab5 serial port.');
const port = new SerialPort({ path, baudRate: 115200 });
const lines = port.pipe(new ReadlineParser());
const send = message => port.write('\n' + JSON.stringify(message) + '\n');
const wait = prefix => new Promise((resolve,reject) => {
  const timeout = setTimeout(() => { lines.off('data', read); reject(Error('Timeout ' + prefix)); }, 6000);
  function read(line) {
    if (line.startsWith(prefix)) { clearTimeout(timeout); lines.off('data',read); resolve(line); }
  }
  lines.on('data',read);
});
const stats = line => Object.fromEntries([...line.matchAll(/(\w+)=(\d+)/g)].map(([,k,v])=>[k,+v]));
const all = process.argv.includes('--all');
const sample = seq => ({ v:1, host:'DEMO / BENCH', seq, time:new Date().toTimeString().slice(0,8),
  cpu:{threads:32,load:Math.round(48+24*Math.sin(seq/3)+15*Math.sin(seq*2.1))},
  net:{rx:Math.round(1e7*(1.6+Math.sin(seq*1.5))),tx:Math.round(1e6*(1.6+Math.sin(seq*.7)))},
  ram:{total:131072,used:83510+(all?seq*20:0)},power:{cpu:101+(all?seq:0),system:610+(all?seq:0)},
  gpus:[{name:'DEMO GPU',id:0,util:all?seq%100:65,total:24576,used:14117,temp:74,watts:225}],gpuCount:1,
  models:[{name:'DEMO Model',source:'vLLM',state:'running',requests:all?seq:3}],modelCount:1
});
await once(port,'open');
try {
  await delay(200);
  const overview=wait('PULSE PAGE 0 ');
  send({cmd:'page',page:0});
  await overview;
  if(process.argv.includes('--scroll')) {
    const result=wait('PULSE SCROLL ');
    send({cmd:'bench-scroll'});
    const line=await result;
    const info=stats(line);
    if(info.ok!==1) throw Error(line);
    console.log({...info,scrollFps:info.frames*1e6/info.us,refreshHz:info.scans*1e6/info.us});
  } else {
    const warm = wait('PULSE ACK 60 ');
    for (let seq=1;seq<=60;seq++) { send(sample(seq)); await delay(20); }
    if ((await warm).includes('standby=1')) throw Error('Select Settings > Prefer > USB before benchmarking.');
    await delay(820);
    const baseline=wait('PULSE STATS ');
    send({cmd:'stats'});
    const start=stats(await baseline);
    let max=0,end=start;
    const t0=performance.now();
    for(let i=1;i<=10;i++) {
      const report=wait('PULSE STATS '), ack=wait('PULSE ACK '+(60+i)+' ');
      send(sample(60+i));
      end=stats(await report);
      max=Math.max(max,end.max_us);
      console.log((await ack).trim());
      await delay(Math.max(1,t0+i*1000-performance.now()));
    }
    const elapsed=(end.us-start.us)/1e6;
    console.log(JSON.stringify({seconds:elapsed,refreshHz:(end.scans-start.scans)/elapsed,
      chartFps:(end.graphs-start.graphs)/elapsed,scans:end.scans-start.scans,frames:end.graphs-start.graphs,worstUs:max}));
    for(const page of [1,2,3,0,3,1,3,2,1,0]) {
      const done=wait('PULSE PAGE ');
      const t=performance.now();
      send({cmd:'page',page});
      console.log((await done).trim(),'roundTripMs='+Math.round(performance.now()-t));
      await delay(180);
    }
  }
} finally {
  port.close();
}
