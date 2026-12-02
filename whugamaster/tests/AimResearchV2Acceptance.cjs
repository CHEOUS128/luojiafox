'use strict';
// Offline evidence checks only. No game, worker, renderer, compiler or bootstrap
// is started. Raw logs are streamed; a failing assertion preserves old outputs.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const readline=require('node:readline'),{createHash}=require('node:crypto');
const {assertObservationContract,canonicalObservation}=require('./aim-research-contract.cjs');
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
const read=file=>JSON.parse(fs.readFileSync(file,'utf8'));
const near=(a,b,label,tolerance=1e-8)=>assert.ok(Number.isFinite(a)&&Number.isFinite(b)&&Math.abs(a-b)<=tolerance,label+': '+a+' vs '+b);
async function* lines(file){
  const input=fs.createReadStream(file,{encoding:'utf8'}),rows=readline.createInterface({input,crlfDelay:Infinity});
  try{for await(const line of rows)if(line.trim())yield JSON.parse(line);}
  finally{rows.close();input.destroy();}
}
const essentialSources=['tests/CausalHitBenchmarkV2.cjs','tests/aim-research-clock.cjs',
  'tests/aim-research-clock-v2.cjs','tests/aim-research-runtime-v2.cjs',
  'tests/aim-research-contract.cjs','tests/HitResearchProcess.cs','src/GameShotTelemetry.cs',
  'src/ArcadeBody.cs','src/Game.cs','simulation-profile.json','web/aim-control.js'];
function physicsShot(shot){
  // Diagnostic tracker status, scores and worker latency may differ. Physical
  // outcomes cannot differ between algorithms when camera control is disabled.
  const keys=['shotId','shotTime','resolveTime','hit','reason','panel','yaw','pitch','physics'];
  return Object.fromEntries(keys.map(k=>[k,shot[k]]));
}
async function validateRun(folder,row,protocol,manifest){
  const reportFile=path.join(folder,row.report),directory=path.dirname(reportFile),report=read(reportFile),config=report.config;
  const scene=protocol.scenes.find(s=>s.name===row.scene),variant=protocol.variants.find(v=>v.name===row.variant);
  assert.ok(scene&&variant,'Registered scene and variant');
  assert.equal(report.workerSha256,manifest.workerSha256,'Frozen worker identity');
  assert.equal(config.seed,row.seed);assert.equal(config.runId,row.scene);assert.equal(config.shots,protocol.shots);
  assert.equal(config.split,protocol.split??'screen');assert.deepEqual(config.workerOptions,variant.options);
  for(const [key,value]of Object.entries({...protocol.common,...scene.options}))
    assert.deepEqual(config[key.replace(/-([a-z])/g,(_,c)=>c.toUpperCase())],value,'Registered condition '+key);
  for(const file of essentialSources)assert.ok(report.sourceHashes[file],'V2 source snapshot required: '+file);
  for(const [file,hash]of Object.entries(report.sourceHashes))
    assert.equal(sha(fs.readFileSync(path.join(directory,'sources',hash,path.basename(file)))),hash,'Frozen bytes '+file);
  assert.equal(report.publicSimulationProfile.tickHz,60);
  const requests=new Map(),delivered=new Map(),inputHash=createHash('sha256'),sizes=new Map();
  let active=null,lastRequest=-1,lastCapture=-1,lastApplied=-1,lastResultSequence=-1;
  let requestCount=0,resultCount=0,observations=0,multiObservationFrames=0,errorCount=0,initialChecked=false;
  let wallTimestampResults=0,missingWallTimestampResults=0,realtimeWallAlignedResults=0;
  let firstPose=null,lastPose=null,initialCaptureTick=null;
  for await(const frame of lines(path.join(directory,'frames.jsonl'))){
    if(frame.kind==='request'){
      const p=frame.packet;assertObservationContract(p);assert.deepEqual(p,canonicalObservation(p),'Canonical order uses legal pixels only');
      assert.equal(active,null,'Single-server worker has one outstanding request');
      assert.ok(!requests.has(p.seq)&&p.seq>lastRequest,'Request sequence strictly increases');
      assert.ok(frame.captureTick>lastCapture&&frame.startTick>=frame.captureTick,'Capture order and causality');
      assert.ok(frame.startTick>=lastApplied,'Next processing cannot start before previous result becomes available');
      near(p.time,frame.captureTick/60,'Capture timestamp');
      near(p.prediction.delaySeconds,(frame.startTick-frame.captureTick)/60,'Queue/transport delay is included once');
      if(!initialChecked){
        // Transport reorder may discard capture 0. Before any result exists,
        // the first processed capture must still use the declared initial view.
        initialCaptureTick=frame.captureTick;
        near(p.yaw,config.initialYaw+config.poseYawBias,'Declared initial yaw');near(p.pitch,config.initialPitch,'Declared initial pitch');
        initialChecked=true;
      }
      if(!config.controlEnabled){
        near(p.yaw,config.initialYaw+config.poseYawBias,'Control-disabled capture yaw is constant');
        near(p.pitch,config.initialPitch,'Control-disabled capture pitch is constant');
      }
      firstPose??={yaw:p.yaw,pitch:p.pitch};lastPose={yaw:p.yaw,pitch:p.pitch};
      for(const armor of p.armors){
        observations++;const key=[armor.number,armor.type,armor.color].join('/');
        if(config.geometryMode==='public-front'){
          if(!sizes.has(key))sizes.set(key,{width:armor.width,height:armor.height});
          const previous=sizes.get(key);near(armor.width,previous.width,'Uniform public-front declared width');
          near(armor.height,previous.height,'Uniform public-front declared height');
        }
      }
      multiObservationFrames+=+(p.armors.length>1);requestCount++;
      inputHash.update(JSON.stringify(p)+'\n');active=frame;requests.set(p.seq,frame);lastRequest=p.seq;lastCapture=frame.captureTick;
    }else if(frame.kind==='result'){
      assert.ok(active,'A result must have an outstanding request');const request=active,p=request.packet,response=frame.response;
      assert.equal(frame.captureTick,request.captureTick);assert.equal(frame.startTick,request.startTick);
      assert.ok(frame.dueTick>=frame.startTick&&frame.applyTick>=frame.dueTick,'No backdated availability');
      assert.ok(frame.applyTick>=lastApplied&&p.seq>lastResultSequence,'Older asynchronous results cannot overwrite newer state');
      near(frame.captureTime,p.time,'Result capture timestamp');near(frame.ageMs,(frame.applyTick-frame.captureTick)*1000/60,'Result age');
      if(frame.frameId!==undefined)assert.equal(frame.frameId,p.seq,'Result/request identity');
      if(response.seq!==undefined)assert.equal(response.seq,p.seq,'Response sequence echo');
      if(response.time!==undefined)near(response.time,p.time,'Response capture-time echo');
      if(response.predictionApplied){
        near(response.predictionDelaySeconds,p.prediction.delaySeconds,'Worker delay echo');
        near(response.planningTime,p.time+p.prediction.delaySeconds,'Planning timestamp counts delay once');
        near(frame.planningTime,response.planningTime,'Logged planning timestamp');
      }
      assert.ok(Number.isFinite(frame.wallRpcMs)&&frame.wallRpcMs>=0);
      const charged=(config.clock==='fixed'?0:frame.wallRpcMs)+config.extraComputeMs;
      near(frame.chargedServiceMs,charged,'Charged service includes measured RPC exactly once');
      if(config.clock!=='realtime')assert.equal(frame.dueTick,frame.startTick+Math.ceil(charged*.06-1e-10),'Service completion tick');
      else assert.ok(frame.dueTick-frame.startTick+1e-8>=charged*.06,'Realtime result cannot hide measured service');
      const hasWallStart=Object.hasOwn(frame,'rpcStartedWallMs'),hasWallEnd=Object.hasOwn(frame,'rpcCompletedWallMs');
      assert.equal(hasWallStart,hasWallEnd,'Wall-origin timestamps must be a complete pair');
      if(hasWallStart){
        assert.ok(Number.isFinite(frame.rpcStartedWallMs)&&frame.rpcStartedWallMs>=0&&
          Number.isFinite(frame.rpcCompletedWallMs)&&frame.rpcCompletedWallMs>=frame.rpcStartedWallMs,'Monotonic RPC wall timestamps');
        near(frame.rpcCompletedWallMs-frame.rpcStartedWallMs,frame.wallRpcMs,'RPC timestamp difference equals measured duration',1e-7);
        wallTimestampResults++;
        if(config.clock==='realtime'){
          assert.ok(frame.rpcStartedWallMs+1e-7>=frame.startTick*1000/60,'Realtime start cannot run before its logical tick');
          const wallReady=Math.ceil(frame.rpcCompletedWallMs*.06-1e-10);
          const wallBound=Math.max(frame.startTick,wallReady)+Math.ceil(config.extraComputeMs*.06-1e-10);
          const serviceBound=frame.startTick+Math.ceil(charged*.06-1e-10);
          assert.equal(frame.dueTick,Math.max(wallBound,serviceBound),'Realtime wall and service lower bounds use max, not double addition');
          assert.ok(frame.applyTick*1000/60+1e-7>=frame.rpcCompletedWallMs+config.extraComputeMs,'Realtime application cannot precede wall availability');
          realtimeWallAlignedResults++;
        }
      }else missingWallTimestampResults++;
      errorCount+=+(response.status==='error');resultCount++;delivered.set(p.seq,frame);
      lastApplied=frame.applyTick;lastResultSequence=p.seq;active=null;
    }else assert.fail('Unknown frame record kind: '+frame.kind);
  }
  assert.ok(requestCount>0&&initialChecked);
  // A realtime call may complete only after the fixed evaluation cutoff. That
  // result is deliberately not applied, and cannot be invented retrospectively.
  assert.ok(requestCount-resultCount===0||requestCount-resultCount===1&&active!==null,'At most one undelivered final call');
  assert.equal(inputHash.digest('hex'),report.inputSha256,'Raw request bytes reproduce declared input digest');
  assert.equal(requestCount,report.workerFrames);assert.equal(resultCount,report.deliveredResults);
  assert.ok(report.workerErrors>=errorCount&&report.workerErrors<=errorCount+(requestCount-resultCount),
    'Only a final undelivered response may contain an additional reported worker error');
  if(config.geometryMode==='public-front')assert.ok(observations>0&&sizes.size>0,'Public-size tier has visible observations');
  const shots=[],seenShots=new Set();let hits=0;
  for await(const shot of lines(path.join(directory,'shots.jsonl'))){
    assert.ok(!seenShots.has(shot.shotId),'Projectile IDs are unique');seenShots.add(shot.shotId);
    assert.equal(typeof shot.hit,'boolean');assert.equal(shot.hit,shot.reason==='armor','Hit labels come from armor collision outcomes');
    assert.ok(!shot.hit||typeof shot.panel==='string'&&shot.panel.length>0,'A hit names a physical damage panel');
    assert.ok(shot.resolveTime>=shot.shotTime);near(shot.shotTime,2+shots.length*.5,'Uniform opportunity schedule');
    const physics=shot.physics;near(physics.muzzleSpeed,22,'Public muzzle-relative speed');
    const inherited=physics.inheritedShooterVelocity,velocity=physics.initialWorldVelocity;
    assert.ok(Array.isArray(inherited)&&inherited.length===3&&Array.isArray(velocity)&&velocity.length===3);
    const direction=[Math.cos(shot.pitch)*Math.cos(shot.yaw),Math.sin(shot.pitch),Math.cos(shot.pitch)*Math.sin(shot.yaw)];
    for(let i=0;i<3;i++)near(velocity[i],22*direction[i]+inherited[i],'Physical initial velocity axis '+i,1e-7);
    const d=shot.diagnostic;
    if(d?.frameId!==null&&d?.frameId!==undefined){
      const applied=delivered.get(d.frameId);assert.ok(applied,'Emission references a delivered result');
      assert.ok(applied.applyTick/60<=shot.shotTime+1e-9,'A projectile cannot use a future result');
      near(d.captureTime,applied.captureTime,'Emission capture identity');near(d.availableAt,applied.applyTick/60,'Emission availability');
      near(d.captureAgeMs,(shot.shotTime-d.captureTime)*1000,'Emission age');
      const latest=[...delivered.entries()].filter(([,f])=>f.applyTick/60<=shot.shotTime+1e-9).at(-1);
      assert.equal(d.frameId,latest[0],'Emission keeps latest available result, not an older asynchronous response');
    }
    if(!config.controlEnabled){
      near(shot.yaw,config.initialYaw,'Disabled-control projectile yaw');near(shot.pitch,config.initialPitch,'Disabled-control projectile pitch');
      assert.equal(d.control.active,false,'Algorithm eligibility cannot enable disabled camera control');
    }
    shots.push(shot);hits+=+shot.hit;
  }
  assert.equal(shots.length,protocol.shots);assert.equal(shots.length,report.actualEmitted);assert.equal(hits,report.hits);
  assert.equal(hits,row.hits);assert.equal(shots.length,row.shots);
  return{scene:row.scene,seed:row.seed,variant:row.variant,requestCount,resultCount,observations,multiObservationFrames,errorCount,
    publicSizes:Object.fromEntries(sizes),controlEnabled:config.controlEnabled,initialCaptureTick,firstPose,lastPose,
    undeliveredAtCutoff:requestCount-resultCount,hits,shots:shots.length,
    clock:config.clock,wallTimestampResults,missingWallTimestampResults,realtimeWallAlignedResults,
    wallCoverage:missingWallTimestampResults?'Legacy fields: scheduler cost/order checked; absolute wall-origin alignment not checked for missing records':
      config.clock==='realtime'?'All delivered results checked against wall-origin start/completion and logical ticks':
        'RPC start/completion duration checked; measured/fixed logical time is deliberately independent of wall origin',
    physicsShots:config.controlEnabled?null:shots.map(physicsShot),dependencyHashes:report.workerDependencyHashes,sourceHashes:report.sourceHashes};
}
async function main(folder,output,{profile='sensor'}={}){
  folder=path.resolve(folder);const protocolBytes=fs.readFileSync(path.join(folder,'protocol.json'));
  const protocol=JSON.parse(protocolBytes),manifest=read(path.join(folder,'manifest.json')),runs=read(path.join(folder,'runs.json'));
  assert.equal(sha(protocolBytes),manifest.protocolSha256,'Predeclared protocol remains unchanged');
  assert.ok(['sensor','general'].includes(profile),'Unknown acceptance profile');
  assert.ok(protocol.variants.length>=2,'Negative control requires algorithm comparison');
  const declared=protocol.scenes.map(s=>({...protocol.common,...s.options}));
  const declaredCoverage={controlDisabled:declared.some(s=>s['control-enabled']===false),
    publicFront:declared.some(s=>s['geometry-mode']==='public-front'),acquisitionOffset:declared.some(s=>s['initial-yaw']||s['initial-pitch'])};
  if(profile==='sensor'){
    assert.ok(declaredCoverage.controlDisabled,'This acceptance profile requires a disabled-control condition');
    assert.ok(declaredCoverage.publicFront,'This acceptance profile requires public-front geometry');
    assert.ok(declaredCoverage.acquisitionOffset,'This acceptance profile requires acquisition offset');
  }
  const expected=new Set(),seen=new Set();
  for(let s=0;s<protocol.scenes.length;s++)for(let n=0;n<protocol.runs;n++)for(const variant of protocol.variants)
    expected.add([protocol.scenes[s].name,protocol.seed+(protocol.scenes[s].seedOffset??s*1000)+n,variant.name].join('/'));
  assert.equal(runs.length,expected.size,'Complete predeclared matrix required');
  const results=[];
  for(const row of runs){
    const key=[row.scene,row.seed,row.variant].join('/');assert.ok(expected.has(key)&&!seen.has(key),'Registered unique run');seen.add(key);
    results.push(await validateRun(folder,row,protocol,manifest));
  }
  let disabledPairs=0;
  for(const reference of results.filter(r=>!r.controlEnabled&&r.variant===protocol.variants[0].name))
    for(const candidate of results.filter(r=>r.scene===reference.scene&&r.seed===reference.seed&&r.variant!==reference.variant)){
      assert.equal(candidate.controlEnabled,false);
      assert.deepEqual(candidate.physicsShots,reference.physicsShots,'Disabled-control physics and every hit are independent of algorithm');
      assert.deepEqual(candidate.dependencyHashes,reference.dependencyHashes);assert.deepEqual(candidate.sourceHashes,reference.sourceHashes);disabledPairs++;
    }
  const report={schema:'whuga-causal-v2-offline-acceptance-v1',passed:true,executedAt:new Date().toISOString(),
    profile,declaredCoverage,
    protocolSha256:manifest.protocolSha256,workerSha256:manifest.workerSha256,validatorSha256:sha(fs.readFileSync(__filename)),
    checkedRuns:results.length,disabledPairs,publicFrontRuns:results.filter(r=>Object.keys(r.publicSizes).length).length,
    totalExistingEmissions:results.reduce((n,r)=>n+r.shots,0),newEmissions:0,
    wallTimestampResults:results.reduce((n,r)=>n+r.wallTimestampResults,0),
    missingWallTimestampResults:results.reduce((n,r)=>n+r.missingWallTimestampResults,0),
    realtimeWallAlignedResults:results.reduce((n,r)=>n+r.realtimeWallAlignedResults,0),
    results:results.map(({physicsShots,dependencyHashes,sourceHashes,...result})=>result),
    limitations:['Offline consistency checks of existing raw evidence; no new worker or projectile execution.',
      'Wall-origin alignment is checked only where the newly recorded fields exist. Older logs receive explicit reduced coverage.',
      'Frame logs and wall-origin fields come from the host; these are not independent hardware timestamps.',
      'Public-front checks uniform declared geometry, not RGB classification or a calibrated physical size measurement.',
      'Truth separation also requires source review; legal pixel values inherently depend on the rendered scene.',
      'Input and snapshot hashes detect inconsistent stored records; they are not a signed independent witness.']};
  if(output){assert.ok(!fs.existsSync(output),'Use a new acceptance report path');fs.mkdirSync(path.dirname(path.resolve(output)),{recursive:true});fs.writeFileSync(output,JSON.stringify(report,null,2)+'\n');}
  console.log(JSON.stringify({passed:true,checkedRuns:report.checkedRuns,disabledPairs,publicFrontRuns:report.publicFrontRuns,
    totalExistingEmissions:report.totalExistingEmissions,wallTimestampResults:report.wallTimestampResults,
    missingWallTimestampResults:report.missingWallTimestampResults,realtimeWallAlignedResults:report.realtimeWallAlignedResults,newEmissions:0}));return report;
}
if(require.main===module){
  const folder=process.argv[2],output=process.argv.find(x=>x.startsWith('--output='))?.slice(9),
    profile=process.argv.find(x=>x.startsWith('--profile='))?.slice(10)??'sensor';
  if(!folder){console.error('Usage: node tests/AimResearchV2Acceptance.cjs CAMPAIGN_DIRECTORY [--profile=sensor|general] [--output=NEW_REPORT.json]');process.exitCode=2;}
  else main(folder,output,{profile}).catch(error=>{console.error(error.stack);process.exitCode=1;});
}
module.exports={main,validateRun};
