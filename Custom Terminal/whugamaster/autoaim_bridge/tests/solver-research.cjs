'use strict';
// Same-observation geometry screen. Truth is scorer-only; the subprocess sees
// only the existing frame protocol. No game shots or image detector are run.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {spawnSync}=require('node:child_process');
const {createHash}=require('node:crypto');
const {canonicalObservation,semanticOutput}=require('../../tests/aim-research-contract.cjs');
const root=path.resolve(__dirname,'../..');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const production=path.resolve(option('production',path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
const candidate=path.resolve(option('worker',path.join(root,'autoaim_bridge/bin-research-geometry/whuga-autoaim-game.exe')));
const directory=path.resolve(option('directory',path.join(root,'开发记录/自瞄研究_20261202/geometry')));
const framesPerCase=Number(option('frames','120'));
const exclusiveTiming=process.argv.includes('--exclusive-timing');
assert.ok(Number.isInteger(framesPerCase)&&framesPerCase>=30&&framesPerCase<=2000);
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
const sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const percentile=(values,q)=>{const v=values.filter(Number.isFinite).sort((a,b)=>a-b);return v.length?v[Math.min(v.length-1,Math.floor((v.length-1)*q))]:null;};
const rms=values=>values.length?Math.sqrt(values.reduce((sum,x)=>sum+x*x,0)/values.length):null;
let seed=101;
function random(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return(seed+.5)/4294967296;}
function gaussian(){return Math.sqrt(-2*Math.log(random()))*Math.cos(2*Math.PI*random());}
function makeCase(name,noise) {
  seed=101+Math.round(noise*1000);const records=[];
  for(let i=0;i<framesPerCase;i++) {
    const time=(i+1)*.04;
    const x=name==='radial'?8-3.6*i/(framesPerCase-1):5;
    const z=name==='oblique'?.2:0,angle=name==='oblique'?.85:0;
    const width=.24,height=.16;
    const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
      const px=x-r*width*Math.sin(angle)/2,pz=z+r*width*Math.cos(angle)/2;
      return [camera.cx+camera.fx*pz/px+noise*gaussian(),camera.cy-camera.fy*u*height/(2*px)+noise*gaussian()];
    });
    const packet=canonicalObservation({schema:'whuga-observation-v1',session:'1234567890abcdef1234567890abcdef',
      seq:i+1,time,reset:i===0,camera,yaw:0,pitch:0,
      armors:[{points,color:'blue',number:3,type:'small',width,height}],
      prediction:{speed:22,gravity:9.7833,delaySeconds:0}});
    records.push({packet,scorerOnly:{observedPanel:[x,-z,0],description:'known fixture plane, used only after subprocess output'}});
  }
  return {name,noisePixels:noise,records};
}
function run(executable,args,records) {
  const process=spawnSync(executable,['--tracking=baseline','--motion-gate',...args],{
    input:records.map(row=>JSON.stringify(row.packet)).join('\n')+'\n',encoding:'utf8',windowsHide:true,
    timeout:60000,maxBuffer:128*1024*1024});
  assert.ifError(process.error);assert.equal(process.status,0,process.stderr);
  const outputs=process.stdout.trim().split(/\r?\n/).map(JSON.parse);
  assert.equal(outputs.length,records.length);return outputs;
}
function noResearch(output) {const copy=semanticOutput(output);delete copy.researchGeometry;return copy;}
function score(records,outputs) {
  const rawErrors=[],trackedErrors=[],pnpMs=[],yawMs=[],solverMs=[],processingMs=[];
  let errors=0,valid=0,tracking=0,pnpCalls=0,fallbackCalls=0,recordedPoses=0;
  for(let i=0;i<outputs.length;i++) {
    const out=outputs[i],truth=records[i].scorerOnly.observedPanel;
    errors+=+(out.status==='error');valid+=+!!out.valid;tracking+=+(out.status==='tracking');
    if(Array.isArray(out.position)&&out.position.every(Number.isFinite))trackedErrors.push(Math.hypot(...out.position.map((v,k)=>v-truth[k])));
    const diag=out.researchGeometry;
    if(diag) {
      pnpCalls+=diag.pnpCalls;fallbackCalls+=diag.fallbackCalls;
      pnpMs.push(diag.pnpMs);yawMs.push(diag.yawMs);solverMs.push(diag.solverMs);
      for(const pose of diag.pnpPoses??[]) {
        recordedPoses++;rawErrors.push(Math.hypot(pose[0]-truth[0],pose[1]-truth[1],pose[2]-truth[2]));
      }
    }
    processingMs.push(out.processingMs);
  }
  const stats=values=>({p50:percentile(values,.5),p95:percentile(values,.95),p99:percentile(values,.99)});
  return {frames:outputs.length,errorFrames:errors,validFrames:valid,trackingFrames:tracking,pnpCalls,fallbackCalls,recordedPoses,
    rawPanelErrorMetres:{count:rawErrors.length,rms:rms(rawErrors),p95:percentile(rawErrors,.95)},
    trackedObservedPanelErrorMetres:{count:trackedErrors.length,rms:rms(trackedErrors),p95:percentile(trackedErrors,.95)},
    costsMs:{pnp:stats(pnpMs),yaw:stats(yawMs),solver:stats(solverMs),worker:stats(processingMs)}};
}
fs.mkdirSync(directory,{recursive:true});
const cases=[],jsonl=[];let parityFrames=0;
for(const noise of [0,.5,1])for(const name of ['frontal','oblique','radial']) {
  const test=makeCase(name,noise),original=run(production,[],test.records);
  // Alternate variant execution order across cases to avoid a fixed warm-up
  // order. A dedicated idle-machine run is still required for speed claims.
  const variants={};
  for(const mode of cases.length%2?['sqpnp','baseline']:['baseline','sqpnp'])variants[mode]=run(candidate,['--pnp='+mode],test.records);
  for(let i=0;i<original.length;i++) {
    assert.deepEqual(noResearch(variants.baseline[i]),noResearch(original[i]),`production baseline parity ${name}/${noise} frame ${i}`);parityFrames++;
    assert.equal(variants.sqpnp[i].researchGeometry?.pnpMethod,'sqpnp');
    assert.ok(variants.sqpnp[i].build.includes('sqpnp-research'),'candidate identity must not reuse production calibration');
    assert.equal(variants.sqpnp[i].quality.calibrated,false);
    jsonl.push({scene:name,noisePixels:noise,frame:i+1,input:test.records[i].packet,scorerOnly:test.records[i].scorerOnly,
      baseline:variants.baseline[i],candidate:variants.sqpnp[i]});
  }
  cases.push({scene:name,noisePixels:noise,baseline:score(test.records,variants.baseline),candidate:score(test.records,variants.sqpnp)});
}
const dataPath=path.join(directory,'solver-frames.jsonl'),data=jsonl.map(row=>JSON.stringify(row)).join('\n')+'\n';
fs.writeFileSync(dataPath,data);
const report={schema:'whuga-geometry-research-v1',date:'2026-12-02',passed:true,baselineParityFrames:parityFrames,
  candidates:{production:{path:production,sha256:sha(production)},research:{path:candidate,sha256:sha(candidate),modes:['baseline','sqpnp']}},
  changed:'Only primary PnP selection IPPE vs SQPnP. Both retain existing iterative fallback, game yaw refinement, Tracker, Planner, control and physics unchanged.',
  timingEvidence:exclusiveTiming?'Serial AB/BA diagnostic run requested on an otherwise idle machine; not yet a measured-cost projectile closed loop.':'Diagnostic costs only; machine may be shared with other tests. Do not conclude speed superiority.',
  environment:{platform:process.platform,cpu:os.cpus()[0]?.model,logicalCpus:os.cpus().length,node:process.version},
  scope:'Same synthetic corners with a declared nominal plate size; no RGB detector, no shots, no F11 or original-program migration acceptance.',
  limitations:['Raw pose error is measured from the newly recorded actual Solver PnP outputs, before yaw refinement.',
    'Tracked observed-panel error is auxiliary and may include association choices; it is not a hit rate.',
    'Normal production binary and original/vendor source are not changed.',
    'No geometry or performance promotion follows automatically from this screen.'],
  dataFile:{path:dataPath,rows:jsonl.length,sha256:createHash('sha256').update(data).digest('hex')},cases,
  sourceSha256:sha(__filename)};
fs.writeFileSync(path.join(directory,'solver-report.json'),JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify({test:'geometry-research',passed:true,parityFrames,caseCount:cases.length,projectiles:0,
  report:path.join(directory,'solver-report.json'),cases:cases.map(c=>({scene:c.scene,noise:c.noisePixels,
    baselineRawRms:c.baseline.rawPanelErrorMetres.rms,candidateRawRms:c.candidate.rawPanelErrorMetres.rms,
    baselineErrors:c.baseline.errorFrames,candidateErrors:c.candidate.errorFrames}))}));
