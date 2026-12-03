'use strict';
// Research-only benchmark. Normal game binaries and historical suites untouched.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),assert=require('node:assert/strict');
const {performance}=require('node:perf_hooks'),{createHash,randomBytes}=require('node:crypto');
const {ResearchClockV2:ResearchClock}=require('./aim-research-clock-v2.cjs');
const {root,sha,rpc,compileFixture,cameraAtScale,projectVisible,unit}=require('./aim-research-runtime-v3.cjs');
const {canonicalObservation}=require('./aim-research-contract.cjs');
// Controller module is selected explicitly and frozen with each experiment.
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const controllerFile=path.resolve(option('controller-file',path.join(root,'web/aim-control.js')));
const controllerSources=JSON.parse(option('controller-sources','[]')).map(p=>path.resolve(p));
const Control=require(controllerFile);
const config={controllerOptions:JSON.parse(option('controller-options','{}')),clock:option('clock','measured'),shots:Number(option('shots','100')),seed:Number(option('seed','200001')),
  motion:option('motion','fullspeed-reversal'),shooterMotion:option('shooter-motion','stationary'),distance:Number(option('distance','5')),
  role:Number(option('role','3')),observationTicks:Number(option('observation-ticks','4')),transportMs:Number(option('transport-ms','20')),
  transportJitterMs:Number(option('transport-jitter-ms','0')),
  extraComputeMs:Number(option('extra-compute-ms','0')),noisePixels:Number(option('noise-pixels','.5')),
  intercept:option('intercept','baseline'),pnp:option('pnp','baseline'),measurement:option('measurement','baseline'),
  measurementPositionSigma:Number(option('measurement-position-sigma','.05')),measurementYawSigmaDeg:Number(option('measurement-yaw-sigma-deg','5')),
  workerOptions:JSON.parse(option('worker-options','[]')),
  cameraScale:Number(option('camera-scale','1')),focalScale:Number(option('focal-scale','1')),sizeScale:Number(option('size-scale','1')),
  geometryMode:option('geometry-mode','ideal'),poseYawBias:Number(option('pose-yaw-bias','0')),
  correlatedPixels:Number(option('correlated-pixels','0')),outlierPixels:Number(option('outlier-pixels','0')),
  dropRate:Number(option('drop-rate','0')),occlusionMs:Number(option('occlusion-ms','0')),
  initialYaw:Number(option('initial-yaw','0')),initialPitch:Number(option('initial-pitch','0')),controlEnabled:option('control-enabled','true')==='true',
  split:option('split','screen'),runId:option('run-id','research'),
  shuffle:option('shuffle','true')==='true'};
const out=path.resolve(option('output',path.join(os.tmpdir(),'whuga-causal-hit')));
const workerExe=path.resolve(option('worker',path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
assert.ok(['stationary','fullspeed-reversal','random-reversal','spin','variable-spin','moving-jump'].includes(config.motion));
assert.ok(['stationary','lateral','fore-aft','diagonal'].includes(config.shooterMotion));
assert.ok(['baseline','iterative'].includes(config.intercept));
assert.ok(['baseline','sqpnp'].includes(config.pnp));
assert.ok(['baseline','scaled'].includes(config.measurement));
assert.ok(Number.isInteger(config.shots)&&config.shots>0&&config.shots<=10000);
assert.ok(Number.isInteger(config.observationTicks)&&config.observationTicks>=1&&config.observationTicks<=60);
for(const n of [config.transportMs,config.transportJitterMs,config.extraComputeMs,config.noisePixels])assert.ok(Number.isFinite(n)&&n>=0);
assert.ok(Array.isArray(config.workerOptions)&&config.workerOptions.every(x=>typeof x==='string'&&/^--[a-z-]+=[a-z0-9.+-]+$/.test(x)));
assert.ok(config.dropRate>=0&&config.dropRate<=1&&config.occlusionMs>=0&&config.occlusionMs<=1000);
assert.ok(config.focalScale>=.9&&config.focalScale<=1.1&&config.sizeScale>=.9&&config.sizeScale<=1.1);
assert.ok(Number.isFinite(config.poseYawBias)&&Math.abs(config.poseYawBias)<=.1);
for(const n of [config.correlatedPixels,config.outlierPixels])assert.ok(Number.isFinite(n)&&n>=0&&n<=10);
assert.ok(Number.isFinite(config.initialYaw)&&Math.abs(config.initialYaw)<=1&&Number.isFinite(config.initialPitch)&&Math.abs(config.initialPitch)<=.5);
const sensorCamera=cameraAtScale(config.cameraScale),camera={...sensorCamera,fx:sensorCamera.fx*config.focalScale,fy:sensorCamera.fy*config.focalScale};
assert.ok(!fs.existsSync(path.join(out,'report.json'))&&!fs.existsSync(path.join(out,'frames.jsonl')),'Use a fresh run directory');
assert.ok(config.controllerOptions&&typeof config.controllerOptions==='object'&&!Array.isArray(config.controllerOptions));
fs.mkdirSync(out,{recursive:true});
const fixture=compileFixture(path.join(out,'fixture'),{geometryMode:config.geometryMode});
const sourceFiles=['ArcadeBody','ArenaTerrain','Game','GameSimulation','SeasonRules','VehicleContact','GamePings','CupProps','CupBattle','GameShotTelemetry'].map(x=>'src/'+x+'.cs').concat([
  'simulation-profile.json','web/aim-control.js','tests/CausalHitBenchmarkV3.cjs','tests/aim-research-clock.cjs','tests/aim-research-clock-v2.cjs',
  'tests/aim-research-runtime-v3.cjs','tests/uniform-body-geometry.cjs','tests/aim-research-contract.cjs','tests/HitResearchProcess.cs','autoaim_bridge/tests/game-body-geometry.cjs',
  'tests/ExportBodyCatalog.cs','tests/CausalCampaignV3.cjs','tests/CompareCausalCampaignV3.cjs']);
const sourcePaths=Object.fromEntries(sourceFiles.map(file=>[file,path.join(root,file)]));
sourcePaths['@fixture-body']=config.geometryMode==='public-uniform'?path.join(out,'fixture/ArcadeBody.uniform.cs'):path.join(root,'src/ArcadeBody.cs');
sourcePaths['@controller']=controllerFile;
for(let i=0;i<controllerSources.length;i++)sourcePaths['@controller-dependency-'+i]=controllerSources[i];
const sourceHashes=Object.fromEntries(Object.entries(sourcePaths).map(([key,file])=>[key,sha(file)]));
const workerHashAtStart=sha(workerExe),workerDependencies=['game-tracking.json','planner-standard3.yaml','hit-calibration.json','opencv_world4120.dll'];
const workerDependencyHashes=Object.fromEntries(workerDependencies.map(name=>[name,sha(path.join(path.dirname(workerExe),name))]));
// Freeze actual bytes before execution; no retrospective source reconstruction.
for(const [file,hash]of Object.entries(sourceHashes)) {
  const destination=path.join(out,'sources',hash,path.basename(file));fs.mkdirSync(path.dirname(destination),{recursive:true});
  fs.copyFileSync(sourcePaths[file],destination);
}
const runId=`${config.runId}-${config.seed}`,clock=new ResearchClock({mode:config.clock,transportMs:config.transportMs,extraComputeMs:config.extraComputeMs});
const shotFile=path.join(out,'shots.jsonl'),frameFile=path.join(out,'frames.jsonl'),truthFile=path.join(out,'scorer-truth.jsonl');
const shots=[],births=new Map(),transport=[],processing=[],rpcTimes=[],ages=[],physicsLag=[],errors=[];
const frames=fs.openSync(frameFile,'w'),truth=fs.openSync(truthFile,'w');
const inputHash=createHash('sha256'),trajectoryHash=createHash('sha256');let workerFrames=0,eligible=0,availableFrames=0,visible=0;
const write=(fd,data)=>fs.writeSync(fd,JSON.stringify(data)+'\n');
const percentile=(list,p)=>{const s=list.slice().sort((a,b)=>a-b);return s[Math.min(s.length-1,Math.floor(s.length*p))]??null;};
async function main() {
  const game=rpc(fixture),workerArgs=['--tracking=baseline','--motion-gate'];
  if(config.intercept!=='baseline'||option('intercept',null)!==null)workerArgs.push('--intercept='+config.intercept);
  if(config.pnp!=='baseline'||option('pnp',null)!==null)workerArgs.push('--pnp='+config.pnp);
  if(config.measurement!=='baseline'||option('measurement',null)!==null)workerArgs.push('--measurement='+config.measurement,
    '--measurement-position-sigma='+config.measurementPositionSigma,'--measurement-yaw-sigma-deg='+config.measurementYawSigmaDeg);
  workerArgs.push(...config.workerOptions);
  const worker=rpc(workerExe,workerArgs,{allowError:true}),control=new Control(config.controllerOptions);
  // Session identity carries no scene name, seed, role or movement information.
  const session=randomBytes(16).toString('hex');
  let state,view={yaw:config.initialYaw,pitch:config.initialPitch},seq=0,lastOutput=null,lastPacket=null,lastAvailable=0,inFlight=null,asyncError=null;
  const wallStart={value:0},warmup=120,finish=warmup+config.shots*30,end=finish+180;
  const consume=events=>{for(const event of events){
    if(event.kind==='fired'){assert.ok(!births.has(event.shotId));births.set(event.shotId,event);}
    else {const birth=births.get(event.shotId);assert.ok(birth,'resolved projectile must have a birth');births.delete(event.shotId);
      shots.push({schema:'whuga-causal-shot-v1',runId,seed:config.seed,split:config.split,shotId:event.shotId,
        shotTime:birth.time,resolveTime:event.time,hit:!!event.hit,reason:event.reason,panel:event.panel,
        yaw:birth.yaw,pitch:birth.pitch,physics:{muzzleSpeed:birth.muzzleSpeed,initialWorldVelocity:birth.initialWorldVelocity,
          inheritedShooterVelocity:birth.inheritedShooterVelocity},diagnostic:birth.diagnostic});}
  }};
  function deliver(tick) {
    const item=clock.take(tick);if(!item)return;
    lastOutput=item.response;lastPacket=item.packet;lastAvailable=tick/60;
    const age=(tick-item.captureTick)/60;ages.push(age*1000);
    if(config.controlEnabled)control.accept(lastOutput,tick/60*1000,{ageMs:age*1000});
    else control.reset('evaluation-control-disabled');
    availableFrames++;
    if(lastOutput.controlEligible)eligible++;
    write(frames,{kind:'result',frameId:lastOutput.seq,captureTick:item.captureTick,startTick:item.startTick,dueTick:item.dueTick,
      applyTick:tick,captureTime:item.packet.time,planningTime:lastOutput.planningTime,wallRpcMs:item.wallMs,
      chargedServiceMs:item.serviceMs,rpcStartedWallMs:item.rpcStartedWallMs,rpcCompletedWallMs:item.rpcCompletedWallMs,
      ageMs:age*1000,response:lastOutput});
  }
  async function start(tick) {
    const item=clock.start(tick);if(!item)return;
    const packet=canonicalObservation(item.packet);assert.equal(Object.hasOwn(packet,'observer'),false);assert.equal(Object.hasOwn(packet.prediction,'origin'),false);
    inputHash.update(JSON.stringify(packet)+'\n');workerFrames++;
    write(frames,{kind:'request',captureTick:item.captureTick,startTick:tick,packet});
    const began=performance.now();
    const complete=response=>{
      const ended=performance.now(),duration=ended-began;rpcTimes.push(duration);if(Number.isFinite(response.processingMs))processing.push(response.processingMs);
      if(response.status==='error')errors.push({frameId:packet.seq,time:packet.time,error:response.error});
      const readyTick=config.clock==='realtime'?Math.ceil((ended-wallStart.value)/1000*60-1e-10):null;
      clock.complete(response,duration,readyTick);
      clock.ready.rpcStartedWallMs=began-wallStart.value;clock.ready.rpcCompletedWallMs=ended-wallStart.value;
    };
    if(config.clock==='realtime')inFlight=worker.ask(packet).then(complete).catch(error=>{asyncError=error;});
    else complete(await worker.ask(packet));
  }
  try {
    const initialized=await game.ask({command:'init',directory:path.join(out,'fixture'),distance:config.distance,role:config.role,
      motion:config.motion,shooterMotion:config.shooterMotion,inheritMotion:true,seed:config.seed});
    state=initialized.state;assert.equal(state.simulation.tickHz,60);assert.equal(state.simulation.inheritShooterMotion,true);
    wallStart.value=performance.now();
    while(state.tick<end) {
      if(asyncError)throw asyncError;
      const tick=state.tick,t=tick/60;
      if(config.clock==='realtime') {
        const wait=t*1000-(performance.now()-wallStart.value);
        if(wait>0)await new Promise(resolve=>setTimeout(resolve,Math.min(wait,17)));
        if(performance.now()-wallStart.value<t*1000)continue;
        physicsLag.push(Math.max(0,performance.now()-wallStart.value-t*1000));
      }
      // Truth is available only to the sensor generator and this scorer log.
      write(truth,{tick,observer:state.observer,target:state.target});
      trajectoryHash.update(JSON.stringify([tick,state.observer.position,state.observer.velocity,state.target])+'\n');
      if(tick%config.observationTicks===0&&tick<finish) {
        const armors=projectVisible(state,view,{...config,seed:config.seed,frame:tick,sensorCamera});
        if(armors.length)visible++;
        const packet={schema:'whuga-observation-v1',session,seq:++seq,time:t,reset:seq===1,camera,
          yaw:view.yaw+config.poseYawBias,pitch:view.pitch,armors,prediction:{speed:22,gravity:9.7833,delaySeconds:0}};
        const transportDelay=Math.max(0,config.transportMs+config.transportJitterMs*(2*unit(config.seed,tick,0,0,0,0x8888)/4294967296-1));
        transport.push(clock.capture(packet,tick,transportDelay));transport.sort((a,b)=>a.arrivalTick-b.arrivalTick);
      }
      while(transport.length&&transport[0].arrivalTick<=tick)clock.arrive(transport.shift());
      deliver(tick);await start(tick);deliver(tick);
      const fire=tick>=warmup&&tick<finish&&(tick-warmup)%30===0;
      const diagnostic=fire?{frameId:lastPacket?.seq??null,captureTime:lastPacket?.time??null,availableAt:lastAvailable,
        captureAgeMs:lastPacket?(t-lastPacket.time)*1000:null,control:control.state,
        output:lastOutput?{valid:lastOutput.valid,status:lastOutput.status,position:lastOutput.position,velocity:lastOutput.velocity,
          time:lastOutput.time,planningTime:lastOutput.planningTime,predictionDelaySeconds:lastOutput.predictionDelaySeconds,
          flightTime:lastOutput.flightTime,yaw:lastOutput.yaw,pitch:lastOutput.pitch,plannerDiagnostics:lastOutput.plannerDiagnostics??null}:null}:null;
      const step=await game.ask({command:'step',yaw:view.yaw,pitch:view.pitch,fire,diagnostic});
      view=control.step(view,1/60,(t+1/60)*1000);state=step.state;consume(step.events);
    }
    if(inFlight)await inFlight;if(asyncError)throw asyncError;
    assert.equal(shots.length,config.shots,'uniform emitted projectiles resolve even when no lock');assert.equal(births.size,0);
    for(const [file,hash]of Object.entries(sourceHashes))assert.equal(sha(sourcePaths[file]),hash,'benchmark source changed during run');
    assert.equal(sha(workerExe),workerHashAtStart,'worker changed during run');
    for(const [file,hash]of Object.entries(workerDependencyHashes))assert.equal(sha(path.join(path.dirname(workerExe),file)),hash,'worker dependency changed during run');
    fs.writeFileSync(shotFile,shots.map(x=>JSON.stringify(x)).join('\n')+'\n');
    const hits=shots.filter(x=>x.hit).length;
    const result={schema:'whuga-causal-benchmark-v3',runId,config,controllerFile,controllerSources,controllerSha256:sha(controllerFile),sourcePaths,hits,scheduledShots:config.shots,actualEmitted:shots.length,
      hitRate:hits/shots.length,hitsPerSecond:hits/(config.shots/2),clock:clock.stats,workerFrames,visibleFrames:visible,
      eligibleResults:eligible,deliveredResults:availableFrames,workerErrors:errors.length,workerSha256:workerHashAtStart,workerDependencyHashes,fixtureSha256:sha(fixture),sourceHashes,workerArgs,
      inputSha256:inputHash.digest('hex'),scorerTrajectorySha256:trajectoryHash.digest('hex'),publicSimulationProfile:state.simulation,
      timing:Object.fromEntries([['workerMs',processing],['rpcMs',rpcTimes],['captureToApplyMs',ages],['physicsWallLagMs',physicsLag]].map(([key,values])=>[key,
        {p50:percentile(values,.5),p95:percentile(values,.95),p99:percentile(values,.99),count:values.length}])),
      wallElapsedSeconds:(performance.now()-wallStart.value)/1000,simulatedSeconds:state.time,
      observationTier:config.geometryMode==='public-uniform'?'public-uniform-panel research world: collision and sensor share generated C# catalog; fixed public class size; NOT production geometry or official size':config.geometryMode==='ideal'?'ideal-corners-known-class-and-actual-panel-geometry; NOT RGB recognition or transfer acceptance':
        'ideal-corners-known-class-public-front-size-all-faces; size mismatch sensitivity, NOT RGB classification',
      timingMeaning:config.clock==='fixed'?'uniform injected service cost; measured CPU ignored explicitly':
        config.clock==='measured'?'actual RPC wall cost rounded up to physics tick, plus injected cost; world logically advances before output applies':
        'independent asynchronous worker; physics follows wall time, catches up after host stalls; actual availability never backdated',
      limitations:['no actual detector/GPU occlusion/network','fixture uses known geometry/class only in sensor generation',
        'physics tick quantization 16.67ms','not official whole-program entry acceptance'],files:{shots:shotFile,frames:frameFile,scorerTruth:truthFile},errors};
    fs.writeFileSync(path.join(out,'report.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));return result;
  }finally {await Promise.allSettled([game.close(),worker.close()]);fs.closeSync(frames);fs.closeSync(truth);}
}
main().catch(error=>{console.error(error.stack);process.exitCode=1;});
