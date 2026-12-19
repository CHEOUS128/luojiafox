'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const folder=path.resolve(process.argv[2]),protocol=JSON.parse(fs.readFileSync(path.join(folder,'protocol.json'))),runs=JSON.parse(fs.readFileSync(path.join(folder,'runs.json')));
const manifest=JSON.parse(fs.readFileSync(path.join(folder,'manifest.json'))),baseline=protocol.variants[0].name;
const sha=data=>createHash('sha256').update(data).digest('hex');
assert.equal(sha(fs.readFileSync(path.join(folder,'protocol.json'))),manifest.protocolSha256,'Protocol bytes match pre-run manifest');
const readLines=file=>fs.readFileSync(file,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const percentile=(values,p)=>{const a=values.slice().sort((a,b)=>a-b);return a.length?a[Math.min(a.length-1,Math.floor(a.length*p))]:null;};
assert.equal(runs.length,protocol.scenes.length*protocol.runs*protocol.variants.length,'Complete predeclared matrix only');
const unique=new Set(),validated=[];
for(const v of manifest.variants){
  const registered=protocol.variants.find(x=>x.name===v.name);assert.ok(registered,'Registered artifact variant');
  assert.equal(v.worker,path.resolve(registered.worker??protocol.worker));
  assert.equal(v.controllerFile,path.resolve(registered.controllerFile??path.join(__dirname,'../web/aim-control.js')));
  assert.deepEqual(v.options,registered.options);assert.deepEqual(v.controllerOptions,registered.controllerOptions??{});
  assert.deepEqual(v.controllerSources,(registered.controllerSources??[]).map(p=>path.resolve(p)));
  // Early development smoke predates artifact copying and is explicitly not
  // selectable. Every screen/guard/holdout campaign must include actual bytes.
  assert.ok(v.artifacts||protocol.split==='harness-smoke-not-selection','Frozen runtime artifacts required');
  for(const [name,item]of Object.entries(v.artifacts??{})){
    assert.equal(sha(fs.readFileSync(path.join(folder,item.path))),item.sha256);
    const expected=name==='worker'?v.workerSha256:name==='controller'?v.controllerSha256:v.dependencyHashes[name];
    if(expected)assert.equal(item.sha256,expected,'Artifact hash agrees with declaration');
  }
}
const expectedKeys=new Set();
for(let s=0;s<protocol.scenes.length;s++)for(let n=0;n<protocol.runs;n++)for(const variant of protocol.variants)
  expectedKeys.add([protocol.scenes[s].name,protocol.seed+(protocol.scenes[s].seedOffset??s*1000)+n,variant.name].join('/'));
let dependencyPairsChecked=0;
for(const row of runs){
  const key=[row.scene,row.seed,row.variant].join('/');assert.ok(!unique.has(key));assert.ok(expectedKeys.has(key),'Registered scene/seed/variant');unique.add(key);
  const reportFile=path.join(folder,row.report),report=JSON.parse(fs.readFileSync(reportFile));
  const shotFile=path.join(path.dirname(reportFile),'shots.jsonl'),shots=readLines(shotFile);
  assert.equal(new Set(shots.map(s=>s.shotId)).size,shots.length,'Unique resolved shots');
  const truth=readLines(path.join(path.dirname(reportFile),'scorer-truth.jsonl'));
  const trajectory=truth.map(s=>JSON.stringify([s.tick,s.observer.position,s.observer.velocity,s.target])+'\n').join('');
  assert.equal(sha(trajectory),report.scorerTrajectorySha256,'Recomputed trajectory checksum');
  assert.equal(shots.length,row.shots);assert.equal(shots.filter(s=>s.hit).length,row.hits);
  assert.equal(row.hits,report.hits);assert.equal(row.shots,report.actualEmitted);assert.equal(row.shots,protocol.shots);
  const pinned=manifest.variants.find(v=>v.name===row.variant);assert.ok(pinned);
  assert.equal(report.workerSha256,pinned.workerSha256);assert.equal(report.controllerSha256,pinned.controllerSha256);
  assert.equal(report.controllerFile,pinned.controllerFile);
  assert.deepEqual(report.workerDependencyHashes,pinned.dependencyHashes);
  assert.deepEqual(report.controllerSources,pinned.controllerSources);
  assert.deepEqual(report.config.controllerOptions,pinned.controllerOptions);
  const scene=protocol.scenes.find(s=>s.name===row.scene),variant=protocol.variants.find(v=>v.name===row.variant);
  assert.deepEqual(report.config.workerOptions,variant.options,'Registered algorithm options');
  assert.equal(report.config.seed,row.seed);assert.equal(report.config.runId,row.scene);assert.equal(report.config.shots,protocol.shots);
  assert.equal(report.config.split,protocol.split??'screen');
  for(const [field,value]of Object.entries({...protocol.common,...scene.options})) {
    const configName=field.replace(/-([a-z])/g,(_,c)=>c.toUpperCase());
    assert.deepEqual(report.config[configName],value,'Registered condition '+field);
  }
  const expectedArgs=['--tracking=baseline','--motion-gate'];
  const supplied={...protocol.common,...scene.options};
  if(supplied.intercept!==undefined)expectedArgs.push('--intercept='+supplied.intercept);
  if(supplied.pnp!==undefined)expectedArgs.push('--pnp='+supplied.pnp);
  if(supplied.measurement!==undefined)expectedArgs.push('--measurement='+supplied.measurement,
    '--measurement-position-sigma='+(supplied['measurement-position-sigma']??.05),'--measurement-yaw-sigma-deg='+(supplied['measurement-yaw-sigma-deg']??5));
  expectedArgs.push(...variant.options);assert.deepEqual(report.workerArgs,expectedArgs,'Actual worker CLI must match declared options');
  for(const [file,hash]of Object.entries(report.sourceHashes))assert.equal(sha(fs.readFileSync(path.join(path.dirname(reportFile),'sources',hash,path.basename(file)))),hash);
  const frames=readLines(path.join(path.dirname(reportFile),'frames.jsonl')),requests=new Map();let timingChecks=0;
  for(const frame of frames){
    if(frame.kind==='request')requests.set(frame.packet.seq,frame);
    else if(frame.kind==='result'){
      // Error packets can lack seq; always identify by the capture/start pair.
      const request=requests.get(frame.frameId)||[...requests.values()].find(r=>r.captureTick===frame.captureTick&&r.startTick===frame.startTick);
      assert.ok(request);assert.equal(request.captureTick,frame.captureTick);
      assert.equal(frame.captureTime,frame.captureTick/60);assert.ok(frame.startTick>=frame.captureTick&&frame.dueTick>=frame.startTick&&frame.applyTick>=frame.dueTick);
      assert.ok(Math.abs(request.packet.prediction.delaySeconds-(frame.startTick-frame.captureTick)/60)<1e-10);
      const charged=(report.config.clock==='fixed'?0:frame.wallRpcMs)+report.config.extraComputeMs;
      assert.ok(Math.abs(charged-frame.chargedServiceMs)<1e-7,'Cost must include measured RPC unless explicitly fixed');
      if(report.config.clock==='measured'||report.config.clock==='fixed')assert.equal(frame.dueTick,
        frame.startTick+Math.ceil(charged*.06-1e-10),'Actual cost is charged once, rounded up');
      else assert.ok(frame.dueTick-frame.startTick+1e-8>=charged*.06,'Wall-clock completion cannot hide service time');
      timingChecks++;
    }
  }
  const shotStates={};let activeShots=0,activeHits=0;
  for(const shot of shots){const state=shot.diagnostic?.output?.status??'no-output';shotStates[state]=(shotStates[state]??0)+1;
    if(shot.diagnostic?.control?.active){activeShots++;activeHits+=+shot.hit;}}
  validated.push({...row,reportData:report,shotTimes:shots.map(s=>s.shotTime),timingChecks,shotStates,activeShots,activeHits,
    inactiveShots:shots.length-activeShots,inactiveHits:row.hits-activeHits,
    pixelCount:frames.filter(r=>r.kind==='request').reduce((n,r)=>n+r.packet.armors.length,0)});
}
let randomState=20261203;const random=()=>{randomState=(Math.imul(randomState,1664525)+1013904223)>>>0;return randomState/4294967296;};
const candidates=protocol.variants.slice(1).map(x=>x.name),confidence=1-.05/candidates.length;
function interval(groups){
  if(groups.some(group=>group.length<2))return[null,null]; // One run cannot estimate between-run uncertainty.
  const samples=[];for(let n=0;n<20000;n++){
  let sum=0;for(const group of groups){let delta=0;for(let j=0;j<group.length;j++)delta+=group[Math.floor(random()*group.length)].difference;sum+=delta/group.length;}
  samples.push(sum/groups.length);
}return[percentile(samples,(1-confidence)/2),percentile(samples,1-(1-confidence)/2)];}
const comparisons=candidates.map(candidate=>{
  const paired=[];for(const a of validated.filter(r=>r.variant===baseline)){
    const b=validated.find(r=>r.variant===candidate&&r.scene===a.scene&&r.seed===a.seed);assert.ok(b);
    const ac={...a.reportData.config},bc={...b.reportData.config};delete ac.workerOptions;delete bc.workerOptions;delete ac.controllerOptions;delete bc.controllerOptions;
    assert.deepEqual(ac,bc,'Only registered worker/controller options may differ');
    const fixedSources=r=>Object.fromEntries(Object.entries(r.sourceHashes).filter(([name])=>!name.startsWith('@controller')));
    assert.deepEqual(fixedSources(a.reportData),fixedSources(b.reportData),'Same physics, sensor, scheduler, and benchmark source');assert.deepEqual(a.reportData.publicSimulationProfile,b.reportData.publicSimulationProfile);
    const allowed=new Set(protocol.allowedWorkerDependencyDifferences??[]);
    const fixedDependencies=r=>Object.fromEntries(Object.entries(r.workerDependencyHashes).filter(([name])=>!allowed.has(name)));
    assert.deepEqual(fixedDependencies(a.reportData),fixedDependencies(b.reportData),'Undeclared runtime dependency change');
    assert.equal(a.reportData.scorerTrajectorySha256,b.reportData.scorerTrajectorySha256,'Exogenous trajectories must be identical within pair');
    if(a.reportData.workerDependencyHashes)dependencyPairsChecked++;
    assert.deepEqual(a.shotTimes,b.shotTimes,'All opportunities fired at fixed times');
    paired.push({scene:a.scene,seed:a.seed,shots:a.shots,beforeHits:a.hits,afterHits:b.hits,difference:(b.hits-a.hits)/a.shots,
      beforeEligible:a.eligibleRatio,afterEligible:b.eligibleRatio,beforeAgeP95:a.ageP95,afterAgeP95:b.ageP95,
      beforeWorkerP95:a.workerP95,afterWorkerP95:b.workerP95,beforeErrors:a.errors,afterErrors:b.errors});
  }
  const strata=protocol.scenes.map(s=>paired.filter(r=>r.scene===s.name));
  const totals=strata.map((group,i)=>{const before=group.reduce((n,r)=>n+r.beforeHits,0),after=group.reduce((n,r)=>n+r.afterHits,0),shots=group.reduce((n,r)=>n+r.shots,0);
    return{scene:protocol.scenes[i].name,shotsPerVariant:shots,beforeHits:before,afterHits:after,beforeRate:before/shots,afterRate:after/shots,
      difference:(after-before)/shots,interval:interval([group]),eligibleMeanBefore:group.reduce((n,r)=>n+r.beforeEligible,0)/group.length,
      eligibleMeanAfter:group.reduce((n,r)=>n+r.afterEligible,0)/group.length};});
  const weakNames=new Set(['target-reversal-5m','target-reversal-8m','self-lateral-5m','both-moving-5m','random-reversal-5m']);
  const weakGroups=strata.filter((g,i)=>weakNames.has(protocol.scenes[i].name));
  return{baseline,candidate,totals,pairedRuns:paired,meanDifference:totals.reduce((n,r)=>n+r.difference,0)/totals.length,interval:interval(strata),
    weak:weakGroups.length===5?{meanDifference:weakGroups.reduce((n,g)=>n+g.reduce((s,r)=>s+r.difference,0)/g.length,0)/5,interval:interval(weakGroups)}:null};
});
const result={schema:'whuga-campaign-comparison-v3',confidence,intervalMethod:'whole paired seed/run bootstrap within scene, equal scenario weights, 20000 resamples; Bonferroni for candidate count; null interval if any stratum has fewer than two runs',
  split:protocol.split??'screen',promotion:false,totalEmissions:validated.reduce((n,r)=>n+r.shots,0),
  validatedRuns:validated.length,timingChecks:validated.reduce((n,r)=>n+r.timingChecks,0),comparisons,
  validationVersion:3,validatorSha256:sha(fs.readFileSync(__filename)),protocolSha256:manifest.protocolSha256,
  registeredMatrixChecked:true,workerOptionsChecked:true,controllerOptionsChecked:true,pairedTrajectoryChecked:true,measuredCostRecomputed:true,dependencyPairsChecked,
  runDiagnostics:validated.map(({reportData,shotTimes,...r})=>r),
  limitations:['screening is exploratory unless predeclared confirmatory holdout','synthetic corner input; geometry/class assumptions stated per run',
    '60 Hz execution quantization; no full RGB or official Linux entry acceptance','candidate throughput and eligibility are not hit rate']};
fs.writeFileSync(path.join(folder,'comparison.json'),JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify({totalEmissions:result.totalEmissions,validatedRuns:result.validatedRuns,timingChecks:result.timingChecks,
  comparisons:comparisons.map(({pairedRuns,...rest})=>rest)}));
