'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const out=path.resolve(process.argv.find(x=>x.startsWith('--output='))?.slice(9)||'开发记录/自瞄研究_20261202/causal-contract');
fs.mkdirSync(out,{recursive:true});
const cases=[['fixed-zero','fixed',0],['measured','measured',0],['measured-plus100','measured',100],['wall-plus100','realtime',100]];
const results=[];
for(const [name,mode,delay]of cases) {
  const directory=path.join(out,name),run=spawnSync(process.execPath,[path.join(__dirname,'CausalHitBenchmark.cjs'),
    '--clock='+mode,'--extra-compute-ms='+delay,'--shots=10','--motion=fullspeed-reversal','--noise-pixels=0','--transport-ms=0','--output='+directory],
    {windowsHide:true,encoding:'utf8',timeout:90000});
  fs.writeFileSync(path.join(out,name+'.log'),run.stdout+run.stderr);assert.ifError(run.error);assert.equal(run.status,0,run.stderr);
  const result=JSON.parse(fs.readFileSync(path.join(directory,'report.json')));
  const frames=fs.readFileSync(path.join(directory,'frames.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse);
  const returns=frames.filter(x=>x.kind==='result');assert.ok(returns.length);
  for(const row of returns) {
    assert.ok(row.applyTick>=row.dueTick&&row.dueTick>=row.startTick);
    assert.ok(row.startTick>=row.captureTick);
    if(delay)assert.ok(row.applyTick-row.startTick>=6,'100ms cannot vanish from simulation');
    if(mode==='measured')assert.ok((row.dueTick-row.startTick)*1000/60+1e-8>=row.wallRpcMs+delay);
  }
  if(delay) {
    assert.ok(result.clock.replaced>0,'bounded queue must replace old waiting frames');
    const truth=fs.readFileSync(path.join(directory,'scorer-truth.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse);
    const first=returns[0];assert.notDeepEqual(truth[first.captureTick].target.position,truth[first.applyTick].target.position,'target moves while worker is unavailable');
  }
  if(mode==='realtime')assert.ok(result.wallElapsedSeconds>=result.simulatedSeconds-.1,'wall-clock run cannot finish faster than world time');
  results.push({name,passed:true,hits:result.hits,shots:result.actualEmitted,clock:result.clock,timing:result.timing,
    wallElapsedSeconds:result.wallElapsedSeconds,simulatedSeconds:result.simulatedSeconds});
}
assert.ok(results[2].clock.started<results[1].clock.started,'slower computation reduces delivered processing capacity');
const report={schema:'whuga-causal-contract-v1',passed:true,cases:results};
fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
