'use strict';
// Explicit multi-binary/control campaign. V2 and production entries untouched.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawn}=require('node:child_process');
const {createHash}=require('node:crypto');
const protocolFile=path.resolve(process.argv[2]),output=path.resolve(process.argv[3]);
const bytes=fs.readFileSync(protocolFile),protocol=JSON.parse(bytes),sha=b=>createHash('sha256').update(b).digest('hex');
assert.ok(protocol.variants.length>=2&&protocol.variants.length<=24);
assert.ok(protocol.scenes.length>0&&new Set(protocol.scenes.map(s=>s.name)).size===protocol.scenes.length);
assert.ok(new Set(protocol.variants.map(v=>v.name)).size===protocol.variants.length);
assert.ok(Number.isInteger(protocol.runs)&&protocol.runs>0&&protocol.runs<=40);
assert.ok(Number.isInteger(protocol.shots)&&protocol.shots>0&&protocol.shots<=1000);
assert.ok(Number.isInteger(protocol.seed)&&protocol.seed>=1);
assert.ok(!fs.existsSync(path.join(output,'protocol.json')),'Use a new campaign directory.');
fs.mkdirSync(output,{recursive:true});fs.writeFileSync(path.join(output,'protocol.json'),bytes);
const source=path.join(__dirname,'CausalHitBenchmarkV3.cjs'),runs=[];
const dependencies=['game-tracking.json','planner-standard3.yaml','hit-calibration.json','opencv_world4120.dll'];
const variants=protocol.variants.map(v=>{
  const worker=path.resolve(v.worker??protocol.worker),controllerFile=path.resolve(v.controllerFile??path.join(__dirname,'../web/aim-control.js'));
  assert.ok(Array.isArray(v.options)&&v.options.every(x=>typeof x==='string'));
  return {...v,worker,controllerFile,controllerOptions:v.controllerOptions??{},controllerSources:(v.controllerSources??[]).map(p=>path.resolve(p)),
    workerSha256:sha(fs.readFileSync(worker)),controllerSha256:sha(fs.readFileSync(controllerFile)),
    dependencyHashes:Object.fromEntries(dependencies.map(n=>[n,sha(fs.readFileSync(path.join(path.dirname(worker),n)))]))};
});
// Freeze executables/config/library bytes once per distinct content. This is
// runtime provenance, not a claim that the full compiler toolchain is frozen.
for(const v of variants){
  v.artifacts={};
  const files={worker:v.worker,controller:v.controllerFile,...Object.fromEntries(dependencies.map(n=>[n,path.join(path.dirname(v.worker),n)])),
    ...Object.fromEntries(v.controllerSources.map((p,i)=>['controller-dependency-'+i,p]))};
  for(const [name,file]of Object.entries(files)){
    const hash=sha(fs.readFileSync(file)),relative=path.join('artifacts',hash,path.basename(file)),destination=path.join(output,relative);
    fs.mkdirSync(path.dirname(destination),{recursive:true});if(!fs.existsSync(destination))fs.copyFileSync(file,destination);
    assert.equal(sha(fs.readFileSync(destination)),hash);v.artifacts[name]={sha256:hash,path:relative};
  }
}
const start={schema:'whuga-campaign-manifest-v3',protocolSha256:sha(bytes),variants,
  startedAt:new Date().toISOString(),concurrency:1,reason:'paired scripts and seeded sensor process; alternating variant order; all opportunities fired'};
fs.writeFileSync(path.join(output,'manifest.json'),JSON.stringify(start,null,2)+'\n');
async function execute(args,log){
  const fd=fs.openSync(log,'w');try{const child=spawn(process.execPath,args,{windowsHide:true,stdio:['ignore',fd,fd]});
    const code=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',resolve);});assert.equal(code,0,'Inspect '+log);
  }finally{fs.closeSync(fd);}
}
async function main(){
  for(let s=0;s<protocol.scenes.length;s++)for(let n=0;n<protocol.runs;n++){
    const scene=protocol.scenes[s],seed=protocol.seed+(scene.seedOffset??s*1000)+n;
    for(const variant of n%2?variants.slice().reverse():variants){
      assert.match(scene.name,/^[a-z0-9-]+$/);assert.match(variant.name,/^[a-z0-9-]+$/);
      const name=scene.name+'-'+seed+'-'+variant.name,directory=path.join(output,name);
      const fixed={...protocol.common,...scene.options,seed,shots:protocol.shots,worker:variant.worker,output:directory,
        'run-id':scene.name,split:protocol.split??'screen','worker-options':JSON.stringify(variant.options),
        'controller-file':variant.controllerFile,'controller-options':JSON.stringify(variant.controllerOptions),
        'controller-sources':JSON.stringify(variant.controllerSources)};
      await execute([source,...Object.entries(fixed).map(([key,value])=>'--'+key+'='+String(value))],path.join(output,name+'.log'));
      const report=JSON.parse(fs.readFileSync(path.join(directory,'report.json')));
      assert.equal(report.workerSha256,variant.workerSha256);assert.equal(report.controllerSha256,variant.controllerSha256);
      assert.deepEqual(report.workerDependencyHashes,variant.dependencyHashes);assert.equal(report.actualEmitted,protocol.shots);
      runs.push({scene:scene.name,seed,variant:variant.name,hits:report.hits,shots:report.actualEmitted,hitRate:report.hitRate,
        eligibleRatio:report.deliveredResults?report.eligibleResults/report.deliveredResults:0,workerP95:report.timing.workerMs.p95,
        rpcP95:report.timing.rpcMs.p95,ageP95:report.timing.captureToApplyMs.p95,errors:report.workerErrors,
        report:path.relative(output,path.join(directory,'report.json'))});
      fs.writeFileSync(path.join(output,'runs.json'),JSON.stringify(runs,null,2)+'\n');console.log(JSON.stringify(runs.at(-1)));
    }
  }
  for(const v of variants){assert.equal(sha(fs.readFileSync(v.worker)),v.workerSha256);assert.equal(sha(fs.readFileSync(v.controllerFile)),v.controllerSha256);}
  const totals=protocol.scenes.map(scene=>({scene:scene.name,variants:Object.fromEntries(variants.map(variant=>{
    const selected=runs.filter(r=>r.scene===scene.name&&r.variant===variant.name),hits=selected.reduce((s,r)=>s+r.hits,0),shots=selected.reduce((s,r)=>s+r.shots,0);
    return[variant.name,{hits,shots,hitRate:hits/shots}];}))}));
  const result={...start,finishedAt:new Date().toISOString(),totalEmissions:runs.reduce((s,r)=>s+r.shots,0),promotion:false,totals};
  fs.writeFileSync(path.join(output,'summary.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));
}
main().catch(e=>{fs.writeFileSync(path.join(output,'failure.txt'),e.stack+'\n');console.error(e);process.exitCode=1;});
