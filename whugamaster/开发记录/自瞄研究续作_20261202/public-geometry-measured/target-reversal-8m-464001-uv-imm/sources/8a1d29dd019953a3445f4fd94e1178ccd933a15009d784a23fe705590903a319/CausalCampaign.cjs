'use strict';
// A frozen explicit campaign: arbitrary public algorithm options, separate
// screen/confirmation seeds, serial AB/BA execution, no automatic promotion.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawn}=require('node:child_process');
const {createHash}=require('node:crypto');
const protocolFile=path.resolve(process.argv[2]),output=path.resolve(process.argv[3]);
const bytes=fs.readFileSync(protocolFile),protocol=JSON.parse(bytes),sha=b=>createHash('sha256').update(b).digest('hex');
assert.ok(protocol.variants.length>=2&&protocol.variants.length<=4);assert.ok(protocol.scenes.length>0);
assert.ok(Number.isInteger(protocol.runs)&&protocol.runs>0&&protocol.runs<=30);
assert.ok(Number.isInteger(protocol.shots)&&protocol.shots>0&&protocol.shots<=100);
assert.ok(Number.isInteger(protocol.seed)&&protocol.seed>=1);
assert.ok(!fs.existsSync(path.join(output,'protocol.json')),'Use a new directory; a completed or partial campaign is immutable.');
fs.mkdirSync(output,{recursive:true});fs.writeFileSync(path.join(output,'protocol.json'),bytes);
const executable=path.resolve(protocol.worker),workerHash=sha(fs.readFileSync(executable));
const source=path.join(__dirname,'CausalHitBenchmarkV2.cjs'),runs=[];
const start={schema:'whuga-campaign-manifest-v2',protocolSha256:sha(bytes),workerSha256:workerHash,
  worker:executable,startedAt:new Date().toISOString(),concurrency:1,reason:'paired scene scripts and seeded sensor process, alternating variant order'};
fs.writeFileSync(path.join(output,'manifest.json'),JSON.stringify(start,null,2));
async function execute(args,log){
  const fd=fs.openSync(log,'w');try{
    const child=spawn(process.execPath,args,{windowsHide:true,stdio:['ignore',fd,fd]});
    const code=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',resolve);});
    assert.equal(code,0,'Inspect '+log);
  }finally{fs.closeSync(fd);}
}
async function main(){
  for(let s=0;s<protocol.scenes.length;s++)for(let n=0;n<protocol.runs;n++){
    const scene=protocol.scenes[s],seed=protocol.seed+(scene.seedOffset??s*1000)+n;
    for(const variant of n%2?protocol.variants.slice().reverse():protocol.variants){
      assert.match(scene.name,/^[a-z0-9-]+$/);assert.match(variant.name,/^[a-z0-9-]+$/);
      const name=scene.name+'-'+seed+'-'+variant.name,directory=path.join(output,name);
      const fixed={...protocol.common,...scene.options,seed,shots:protocol.shots,worker:executable,output:directory,
        'run-id':scene.name,split:protocol.split??'screen','worker-options':JSON.stringify(variant.options)};
      const args=[source,...Object.entries(fixed).map(([key,value])=>'--'+key+'='+String(value))];
      await execute(args,path.join(output,name+'.log'));
      const report=JSON.parse(fs.readFileSync(path.join(directory,'report.json')));
      assert.equal(report.workerSha256,workerHash);assert.equal(report.actualEmitted,protocol.shots);
      runs.push({scene:scene.name,seed,variant:variant.name,hits:report.hits,shots:report.actualEmitted,hitRate:report.hitRate,
        eligibleRatio:report.eligibleResults/report.deliveredResults,workerP95:report.timing.workerMs.p95,
        rpcP95:report.timing.rpcMs.p95,ageP95:report.timing.captureToApplyMs.p95,errors:report.workerErrors,
        report:path.relative(output,path.join(directory,'report.json'))});
      fs.writeFileSync(path.join(output,'runs.json'),JSON.stringify(runs,null,2)+'\n');console.log(JSON.stringify(runs.at(-1)));
    }
  }
  assert.equal(sha(fs.readFileSync(executable)),workerHash,'Candidate changed during campaign');
  const totals=protocol.scenes.map(scene=>({scene:scene.name,variants:Object.fromEntries(protocol.variants.map(variant=>{
    const selected=runs.filter(r=>r.scene===scene.name&&r.variant===variant.name),hits=selected.reduce((s,r)=>s+r.hits,0),shots=selected.reduce((s,r)=>s+r.shots,0);
    return[variant.name,{hits,shots,hitRate:hits/shots}];}))}));
  const result={...start,finishedAt:new Date().toISOString(),totalEmissions:runs.reduce((s,r)=>s+r.shots,0),promotion:false,totals};
  fs.writeFileSync(path.join(output,'summary.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));
}
main().catch(e=>{fs.writeFileSync(path.join(output,'failure.txt'),e.stack+'\n');console.error(e);process.exitCode=1;});
