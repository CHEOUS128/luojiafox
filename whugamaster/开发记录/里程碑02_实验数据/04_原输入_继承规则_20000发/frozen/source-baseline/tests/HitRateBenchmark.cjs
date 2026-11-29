'use strict';
// Deterministic real-Game projectile scoring, not a centre-distance hit proxy.
// Analytic visible corners replace recognition. No target truth enters worker IO.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {spawn,spawnSync}=require('node:child_process'),{createInterface}=require('node:readline');
const assert=require('node:assert/strict'),{createHash,randomBytes}=require('node:crypto');
const {geometry}=require('../autoaim_bridge/tests/game-body-geometry.cjs');
const {advanceInterval,captureObservation,deliverObservation}=require('./hit-benchmark-clock.cjs');
const root=path.resolve(__dirname,'..');
const option=(name,fallback)=>process.argv.find(a=>a.startsWith('--'+name+'='))?.slice(name.length+3)??fallback;
const directory=path.resolve(option('directory',path.join(os.tmpdir(),'whuga-hit-benchmark')));
fs.mkdirSync(directory,{recursive:true});
const workerExe=path.resolve(option('worker',path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
const report=option('report',path.join(directory,'hit-report.json'));
const shotFile=option('jsonl',path.join(directory,'hit-shots.jsonl'));
const tracking=option('tracking','baseline'),shotCount=Number(option('shots-per-case',option('shots','100'))),runs=Number(option('runs','1'));
const selected=option('motion','fullspeed-reversal'),distance=Number(option('distance','5')),role=Number(option('role','3'));
const shooterMotion=option('shooter-motion','stationary'),inputContract=option('input-contract','original');
const inheritMotion=process.argv.includes('--inherit-motion');
const projectileRule=inheritMotion?'muzzle-relative-with-motion':'world-fixed-no-motion';
const baseSeed=Number(option('seed','101')),runIdPrefix=option('run-id',`${tracking}-${selected}-${shooterMotion}-${distance}-${role}-${baseSeed}`),split=option('split','test');
let seed=baseSeed,runId=runIdPrefix;
const observationTicks=Number(option('observation-ticks','4')),noise=Number(option('noise-pixels','0'));
const delayTicks=Number(option('delay-ticks','0'));
const controllerFile=path.resolve(option('controller-file',path.join(root,'web/aim-control.js')));
const motionGate=process.argv.includes('--motion-gate');
const workerArgs=tracking==='legacy'?[]:[`--tracking=${tracking}`,motionGate?'--motion-gate':'--no-motion-gate',...['q-max','q-gain','q-attack','q-recovery'].flatMap(k=>option(k,null)===null?[]:[`--${k}=${option(k)}`])];
assert.ok(Number.isInteger(shotCount)&&shotCount>0&&shotCount<=10000);
assert.ok(Number.isInteger(runs)&&runs>0&&runs<=100);
assert.ok(['stationary','fullspeed-reversal','random-reversal','spin','moving-jump'].includes(selected));
assert.ok(['stationary','lateral','fore-aft','diagonal'].includes(shooterMotion));
assert.ok(['original','legacy-world'].includes(inputContract));
assert.ok(Number.isInteger(observationTicks)&&observationTicks>0);
assert.ok(Number.isInteger(delayTicks)&&delayTicks>=0&&delayTicks<=30);
const executable=path.join(directory,'hit-benchmark-process.exe');
const sourceNames=['ArcadeBody','ArenaTerrain','Game','GameSimulation','SeasonRules','VehicleContact','GamePings','CupProps','CupBattle','GameShotTelemetry'];
const productionGame=fs.readFileSync(path.join(root,'src/Game.cs'),'utf8'),movementCall='        MoveVehicles();';
assert.equal(productionGame.split(movementCall).length-1,1,'exactly one guarded test driver hook');
const benchmarkGame=path.join(directory,'Game.benchmark.cs');
fs.writeFileSync(benchmarkGame,productionGame.replace(movementCall,'        BenchmarkMoveVehicles();'));
const csc=path.join(process.env.WINDIR||'C:/Windows','Microsoft.NET/Framework64/v4.0.30319/csc.exe');
const compile=spawnSync(csc,['/nologo','/optimize+','/codepage:65001','/r:System.Core.dll','/r:System.Web.Extensions.dll',
  '/resource:'+path.join(root,'simulation-profile.json')+',simulation-profile.json','/out:'+executable,...sourceNames.map(n=>n==='Game'?benchmarkGame:path.join(root,'src',n+'.cs')),path.join(__dirname,'HitBenchmarkProcess.cs')],{encoding:'utf8',windowsHide:true});
assert.ifError(compile.error);assert.equal(compile.status,0,compile.stdout+compile.stderr);
if(process.argv.includes('--compile-only')){console.log(JSON.stringify({executable}));process.exit(0);}
const wrap=a=>Math.atan2(Math.sin(a),Math.cos(a));
const camera={width:640,height:360,fx:180/Math.tan(31*Math.PI/180),fy:180/Math.tan(31*Math.PI/180),cx:319.5,cy:179.5};
const panelCache=new Map();let rng=seed>>>0;
function random(){rng=(Math.imul(rng,1664525)+1013904223)>>>0;return (rng+.5)/4294967296;}
function gaussian(){return Math.sqrt(-2*Math.log(random()))*Math.cos(2*Math.PI*random());}
function visible(state,view){
  const {target,observer}=state;
  if(!panelCache.has(target.role))panelCache.set(target.role,geometry(target.role));
  const panels=panelCache.get(target.role),cy=Math.cos(view.yaw),sy=Math.sin(view.yaw),cp=Math.cos(view.pitch),sp=Math.sin(view.pitch),armors=[];
  for(let i=0;i<4;i++) {
    const p=panels[i],angle=target.yaw+i*Math.PI/2,normal=[Math.cos(angle),0,Math.sin(angle)],right=[Math.sin(angle),0,-Math.cos(angle)];
    const center=[target.position[0]+p.radius*normal[0],target.position[1]+p.centerHeight,target.position[2]+p.radius*normal[2]];
    if(normal.reduce((s,v,k)=>s+v*(observer.position[k]-center[k]),0)<=0)continue;
    let good=true;
    const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=> {
      const world=center.map((v,k)=>v+right[k]*r*p.width/2+(k===1?u*p.height/2:0)),delta=world.map((v,k)=>v-observer.position[k]);
      const f=delta[0]*cy+delta[2]*sy,depth=f*cp+delta[1]*sp;
      if(depth<=.035||depth>50)good=false;
      return [camera.cx+camera.fx*(delta[2]*cy-delta[0]*sy)/depth+noise*gaussian(),camera.cy-camera.fy*(delta[1]*cp-f*sp)/depth+noise*gaussian()];
    });
    if(!good || points.some(([x,y])=>x<0||x>639||y<0||y>359))continue;
    if(points.some((p,j)=>Math.hypot(p[0]-points[(j+1)%4][0],p[1]-points[(j+1)%4][1])<2))continue;
    armors.push({points,color:'blue',number:target.role,type:target.role===1?'big':'small',width:p.width,height:p.height});
  }
  return armors;
}
function rpc(exe,args=[]) {
  const child=spawn(exe,args,{cwd:path.dirname(exe),windowsHide:true});let pending,stderr='';
  child.stderr.on('data',b=>{stderr=(stderr+b).slice(-8000);});
  createInterface({input:child.stdout}).on('line',line=>{if(!pending)return;const p=pending;pending=null;clearTimeout(p.timer);try{p.resolve(JSON.parse(line));}catch(e){p.reject(Error(e.message+' from '+exe+': '+line.slice(0,1500)));}});
  child.on('exit',code=>{if(pending){clearTimeout(pending.timer);pending.reject(Error(`${exe} exited ${code}: ${stderr}`));pending=null;}});
  child.on('error',e=>{if(pending){clearTimeout(pending.timer);pending.reject(e);pending=null;}});
  return {ask(value){assert.ok(!pending,'one request at a time');return new Promise((resolve,reject)=>{pending={resolve,reject,timer:setTimeout(()=>{pending=null;reject(Error('RPC timeout: '+stderr));child.kill();},30000)};child.stdin.write(JSON.stringify(value)+'\n');});},async close(){child.stdin.end();if(child.exitCode===null)await new Promise(r=>child.once('exit',r));}};
}
function wilson(hits,n){if(!n)return [null,null];const z=1.959963984540054,p=hits/n,d=1+z*z/n,c=(p+z*z/(2*n))/d,w=z*Math.sqrt(p*(1-p)/n+z*z/(4*n*n))/d;return [Math.max(0,c-w),Math.min(1,c+w)];}
async function main(){
  const controllerOptions={pitchOffset:0,...(option('gain',null)===null?{}:{gain:Number(option('gain'))}),
    ...(option('observed-rate-blend',null)===null?{}:{observedRateBlend:Number(option('observed-rate-blend'))})};
  const game=rpc(executable),worker=rpc(workerExe,workerArgs),Controller=require(controllerFile),control=new Controller(controllerOptions);
  const evaluatorPath=path.join(root,'web/aim-quality.js'),evaluator=fs.existsSync(evaluatorPath)?require(evaluatorPath):null;
  const session=randomBytes(16).toString('hex'),fired=new Map(),rows=[],layers={},errors=[],targetHistory=[],pairedResults=new Map();
  const trajectoryHash=createHash('sha256'),workerInputHash=createHash('sha256');
  const trajectorySummary={shooterMin:[Infinity,Infinity,Infinity],shooterMax:[-Infinity,-Infinity,-Infinity],targetMin:[Infinity,Infinity,Infinity],targetMax:[-Infinity,-Infinity,-Infinity]};
  let workerInputFrames=0,lastPacket=null;
  function recordState(s){
    trajectoryHash.update(JSON.stringify([s.tick,s.observer.position,s.target.position,s.target.yaw])+'\n');
    for(const [name,position] of [['shooter',s.observer.position],['target',s.target.position]])for(let k=0;k<3;k++){
      trajectorySummary[name+'Min'][k]=Math.min(trajectorySummary[name+'Min'][k],position[k]);
      trajectorySummary[name+'Max'][k]=Math.max(trajectorySummary[name+'Max'][k],position[k]);
    }
  }
  let current;
  let view={yaw:0,pitch:0},output=null,outputAvailableAt=0,seq=0,actualEmitted=0,visibleFrames=0,trackedFrames=0,streak=0,maxStreak=0,processing=[];
  const observations=[];
  const warmupTicks=120,shotEvery=30,finishTick=warmupTicks+shotCount*shotEvery,drainTicks=180;
  function consume(events){for(const e of events){if(e.kind==='fired'){fired.set(e.shotId,e);if(!e.diagnostic?.layer)actualEmitted++;}else {
    const birth=fired.get(e.shotId);assert.ok(birth,'resolution has a matching emitted projectile');fired.delete(e.shotId);
    const layer=birth.diagnostic?.layer||'actual';layers[layer]??={shots:0,hits:0,reasons:{}};const tally=layers[layer];tally.shots++;tally.hits+=+e.hit;tally.reasons[e.reason]=(tally.reasons[e.reason]||0)+1;
    if(layer!=='actual')pairedResults.set(`${birth.diagnostic.actualShotId}/${layer}`,!!e.hit);
    if(layer==='actual') rows.push({runId,scene:selected,shooterMotion,inputContract,inheritMotion,projectileRule,seed,split,tracking,shooterRole:3,targetRole:role,distance,noisePixels:noise,observationTicks,delayTicks,
      projectileSpeed:22,gravity:9.7833,observationProfile:birth.diagnostic?.quality?.domain??(inputContract==='original'?'whugamaster-original-input-v2':'whugamaster-visible-corners-v1'),
      shotId:e.shotId,shotTime:birth.time,resolveTime:e.time,yaw:birth.yaw,pitch:birth.pitch,hit:!!e.hit,reason:e.reason,panel:e.panel,
      quality:birth.diagnostic?.quality??null,output:birth.diagnostic?.output??null,
      physics:{muzzleSpeed:birth.muzzleSpeed,initialWorldVelocity:birth.initialWorldVelocity,inheritedShooterVelocity:birth.inheritedShooterVelocity,isInheritingShooterMotion:birth.isInheritingShooterMotion},
      observation:birth.diagnostic?.observation??null,
      evaluation:{estimatedImpactPosition:birth.diagnostic?.estimatedImpactPosition??null,scorerOnly:birth.diagnostic?.scorerOnly??null}});
  }}}
  try{
    const initialized=await game.ask({command:'init',directory,distance,role,motion:selected,shooterMotion,inheritMotion,seed});
    if(initialized.error)throw Error(initialized.error);current=initialized.state;targetHistory.push(current.target);recordState(current);
    assert.equal(current.simulation.inheritShooterMotion,inheritMotion,'public production simulation profile matches the requested physics domain');
    assert.equal(current.simulation.gravity,9.7833);assert.equal(current.simulation.tickHz,60);
    while(current.tick<finishTick+drainTicks){
      const t=current.time;
      if(current.tick%observationTicks===0){
        const armors=visible(current,view);
        const frame={schema:'whuga-observation-v1',session,seq:++seq,time:t,reset:seq===1,camera,yaw:view.yaw,pitch:view.pitch,
          armors,prediction:{speed:22,gravity:9.7833,delaySeconds:0}};
        if(inputContract==='legacy-world'){frame.observer={position:current.observer.position};frame.prediction.origin=current.observer.position;}
        observations.push(captureObservation(frame,current.tick,delayTicks));
      }
      while(observations.length&&observations[0].availableTick<=current.tick){
        const captured=observations.shift(),packet=deliverObservation(captured,current.tick,inputContract==='legacy-world'?current.observer.position:undefined);
        if(inputContract==='original'){
          assert.deepEqual(Object.keys(packet).sort(),['armors','camera','pitch','prediction','reset','schema','seq','session','time','yaw']);
          assert.deepEqual(Object.keys(packet.prediction).sort(),['delaySeconds','gravity','speed']);
        }
        lastPacket=packet;workerInputFrames++;workerInputHash.update(JSON.stringify(packet)+'\n');
        output=await worker.ask(packet);outputAvailableAt=t;
        assert.notEqual(output.status,'error',JSON.stringify(output));
        control.accept(output,t*1000,{ageMs:(t-packet.time)*1000});
        if(packet.armors.length)visibleFrames++;
        if(packet.armors.length&&output.status==='tracking'){trackedFrames++;streak=0;}else if(packet.armors.length){streak+=observationTicks/60;maxStreak=Math.max(maxStreak,streak);}
        if(Number.isFinite(output.processingMs))processing.push(output.processingMs);
      }
      const fire=current.tick>=warmupTicks&&current.tick<finishTick&&(current.tick-warmupTicks)%shotEvery===0;
      const ageSeconds=output?Math.max(0,t-outputAvailableAt):0;
      const quality=evaluator&&output?.quality?evaluator.evaluate(output.quality,{yaw:view.yaw,pitch:view.pitch,ageSeconds,projectileRule}):output?.quality??null;
      const diagnostic=fire?{quality,observation:lastPacket,scorerOnly:{observer:current.observer,target:current.target},output:output?{build:output.build,status:output.status,valid:output.valid,coordinateFrame:output.coordinateFrame,position:output.position,center:output.center,velocity:output.velocity,flightTime:output.flightTime,time:output.time,
        captureTime:output.time,availableAt:outputAvailableAt,predictionDelaySeconds:output.predictionDelaySeconds}:null,
        estimatedImpactPosition:output?.quality?.predictedImpactPosition??null,
        referenceAngle:output?.valid?{yaw:output.predictedTargetYaw,pitch:output.predictedTargetPitch}:null,
        mpcAngle:output?.valid?{yaw:output.yaw,pitch:output.pitch}:null}:null;
      const interval=await advanceInterval({view,time:t,dt:1/60,control,submit:axis=>game.ask({command:'step',yaw:axis.yaw,pitch:axis.pitch,fire,diagnostic})});
      const step=interval.response;view=interval.view;
      if(step.error)throw Error(step.error);current=step.state;targetHistory.push(current.target);recordState(current);consume(step.events);
    }
    assert.equal(actualEmitted,shotCount,'uniform schedule emits exactly the requested number of real projectiles');
    assert.equal(rows.length,shotCount,'every real projectile resolves once');
    assert.equal(fired.size,0,'all diagnostic and actual trajectories resolve');
    const estimateErrors=[];
    for(const row of inputContract==='legacy-world'?rows:[]){
      const point=row.evaluation.estimatedImpactPosition,at=((row.output?.time??0)+(row.output?.predictionDelaySeconds??0)+(row.output?.flightTime??0))*60;
      const before=targetHistory[Math.floor(at)],after=targetHistory[Math.ceil(at)];
      if(!Array.isArray(point)||!before||!after)continue;
      const alpha=at-Math.floor(at),position=before.position.map((x,k)=>x+(after.position[k]-x)*alpha),yaw=before.yaw+wrap(after.yaw-before.yaw)*alpha;
      const panels=panelCache.get(role);if(!panels)continue;
      const best=Math.min(...panels.map((p,i)=>Math.hypot(point[0]-position[0]-p.radius*Math.cos(yaw+i*Math.PI/2),point[1]-position[1]-p.centerHeight,point[2]-position[2]-p.radius*Math.sin(yaw+i*Math.PI/2))));
      row.evaluation.predictionTargetTime=at/60;row.evaluation.futureBoardCenterErrorMetres=best;estimateErrors.push(best);
    }
    estimateErrors.sort((a,b)=>a-b);
    const paired={};
    for(const layer of ['referenceAngle','mpcAngle']){
      const p=paired[layer]={bothHit:0,actualOnlyHit:0,diagnosticOnlyHit:0,bothMiss:0,missing:0};
      for(const row of rows){const diagnostic=pairedResults.get(`${row.shotId}/${layer}`);row[layer+'Hit']=diagnostic??null;if(diagnostic===undefined){p.missing++;continue;}p[row.hit?(diagnostic?'bothHit':'actualOnlyHit'):(diagnostic?'diagnosticOnlyHit':'bothMiss')]++;}
    }
    for(const v of Object.values(layers)){v.hitRate=v.hits/v.shots;v.wilson95=wilson(v.hits,v.shots);v.hitsPerSecond=v.hits/(shotCount/2);}
    processing.sort((a,b)=>a-b);
    const trajectoryDigest=trajectoryHash.digest('hex');
    for(const row of rows)row.runTrajectorySha256=trajectoryDigest;
    const result={schema:'whuga-real-projectile-benchmark-v2',runId,scene:selected,shooterMotion,inputContract,inheritMotion,projectileRule,projectileRuleDescription:inheritMotion?'production: 22m/s muzzle-relative + physical previous-interval shooter velocity':'production profile override: 22m/s world velocity, no inheritance',seed,split,tracking,motionGate,workerArgs,workerSha256:createHash('sha256').update(fs.readFileSync(workerExe)).digest('hex'),
      publicSimulationProfile:current.simulation,
      fixtureSourceSha256:createHash('sha256').update(fs.readFileSync(path.join(root,'src/Game.cs'))).digest('hex'),distance,targetRole:role,fullSpeedMetresPerSecond:current.fullSpeedMetresPerSecond,
      driverSourceSha256:createHash('sha256').update(fs.readFileSync(path.join(__dirname,'HitBenchmarkProcess.cs'))).digest('hex'),
      controllerSha256:createHash('sha256').update(fs.readFileSync(controllerFile)).digest('hex'),
      controllerOptions,
      trajectorySha256:trajectoryDigest,trajectorySummary,workerInputFrames,workerInputSha256:workerInputHash.digest('hex'),
      inputBoundary:inputContract==='original'?'Only projected armor corners, frame time, optical yaw/pitch, configured intrinsics/geometry, speed/gravity/delay; no engine observer/origin/velocity':'Explicit historical legacy world-position adaptation; not the original-input milestone',
      scheduledShots:shotCount,actualEmitted,durationSeconds:shotCount/2,uniformFrequencyHz:2,observationTicks,delayTicks,noisePixels:noise,
      score:'actual production Game projectile nearest-contact outcomes; diagnostic shadow shots have zero damage',
      assumptions:'analytic visible-corner observations, no GPU occlusion or network; all engine positions confined to scripted driver, projection and scorer; test-only movement heading calls production MoveVehicles',
      visibleFrames,trackedFrames,trackingFraction:visibleFrames?trackedFrames/visibleFrames:null,maxVisibleUntrackedSeconds:maxStreak,
      processingP50:processing[Math.floor(processing.length*.5)]??null,processingP95:processing[Math.floor(processing.length*.95)]??null,layers,paired,
      futureBoardCenterErrorP50:estimateErrors[Math.floor(estimateErrors.length*.5)]??null,futureBoardCenterErrorP90:estimateErrors[Math.floor(estimateErrors.length*.9)]??null,
      diagnosticInterpretation:'reference/MPC shadow shots use the held output at the same actual shot time; cached-reference timing differs from camera rate extrapolation, so rate differences alone do not isolate execution loss',errors};
    fs.writeFileSync(report,JSON.stringify(result,null,2)+'\n');fs.writeFileSync(shotFile,rows.map(JSON.stringify).join('\n')+'\n');
    console.log(JSON.stringify(result));
    return {result,rows};
  }finally{await Promise.allSettled([game.close(),worker.close()]);}
}
async function suite(){const results=[],rows=[];for(let i=0;i<runs;i++){seed=baseSeed+i;runId=runIdPrefix+(runs>1?'-r'+String(i+1).padStart(2,'0'):'');rng=seed>>>0;const one=await main();results.push(one.result);rows.push(...one.rows);}
  fs.writeFileSync(shotFile,rows.map(JSON.stringify).join('\n')+'\n');
  if(runs>1)fs.writeFileSync(report,JSON.stringify({schema:'whuga-real-projectile-suite-v1',runs:results,totalShots:rows.length,hits:rows.filter(x=>x.hit).length,hitRate:rows.filter(x=>x.hit).length/rows.length},null,2)+'\n');}
suite().catch(e=>{console.error(e.stack);process.exitCode=1;});
