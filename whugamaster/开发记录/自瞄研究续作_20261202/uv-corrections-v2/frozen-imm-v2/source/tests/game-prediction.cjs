'use strict';
// The fixture owns world positions solely to project pixels. No position or
// velocity is sent to the worker. These are interface/geometry checks, not hit rates.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const executable=path.resolve(process.env.WHUGA_WORKER_EXE||path.join(__dirname,'../bin/whuga-autoaim-game.exe'));
const camera={width:960,height:540,fx:600,fy:600,cx:480,cy:270};
const schema='whuga-observation-v1',session='1234567890abcdef1234567890abcdef';
const speed=22,gravity=9.7833;let checks=0;
function ok(value,message){assert.ok(value,message);checks++;}
function close(value,expected,tolerance,message){ok(Math.abs(value-expected)<=tolerance,`${message}: ${value} vs ${expected}`);}
const norm=v=>Math.hypot(...v),sub=(a,b)=>a.map((v,i)=>v-b[i]),auto=p=>[p[0],-p[2],p[1]];
function observation(center,observer,yaw=0,pitch=0){
  const width=.247,height=.1736;
  const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([right,up])=>{
    const [x,y,z]=sub([center[0],center[1]+up*height/2,center[2]+right*width/2],observer);
    const forward=x*Math.cos(yaw)+z*Math.sin(yaw),side=-x*Math.sin(yaw)+z*Math.cos(yaw);
    const depth=forward*Math.cos(pitch)+y*Math.sin(pitch),vertical=y*Math.cos(pitch)-forward*Math.sin(pitch);
    return [camera.cx+camera.fx*side/depth,camera.cy-camera.fy*vertical/depth];
  });
  return {points,color:'red',number:3,type:'small',width,height};
}
function prediction(delaySeconds=0){return {speed,gravity,delaySeconds};}
function frame(seq,center=[5,.6,1],observer=[1,.6,1],extra={}){
  const yaw=extra.yaw??0,pitch=extra.pitch??0;
  return {schema,session,seq,time:seq*.02,reset:seq===1,camera,yaw,pitch,
    armors:[observation(center,observer,yaw,pitch)],...extra};
}
function run(frames){
  const result=spawnSync(executable,{input:frames.map(f=>JSON.stringify(f)).join('\n')+'\n',encoding:'utf8',timeout:30000,maxBuffer:16*1024*1024,windowsHide:true});
  assert.ifError(result.error);assert.equal(result.status,0,result.stderr);
  const output=result.stdout.trim().split(/\r?\n/).map(line=>JSON.parse(line));
  assert.equal(output.length,frames.length,result.stdout+'\n'+result.stderr);return output;
}
function arcError(result){
  const target=result.armors.reduce((a,b)=>Math.hypot(b[0],b[1])<Math.hypot(a[0],a[1])?b:a);
  const planar=Math.hypot(target[0],target[1]),flight=planar/(speed*Math.cos(result.predictedTargetPitch));
  return {heightError:speed*Math.sin(result.predictedTargetPitch)*flight-gravity*flight*flight/2-target[2],
    yawError:Math.atan2(-target[1],target[0])-result.predictedTargetYaw,flight};
}
const staticResult=run([frame(1,undefined,undefined,{prediction:prediction()})])[0];
ok(staticResult.valid&&staticResult.predictionApplied&&staticResult.planControl,'original Planner produces a virtual view command');
ok(staticResult.coordinateFrame==='rotation-stabilized-camera-origin','camera-origin semantics explicit');
ok(staticResult.inputProfile==='competition-observation-v1','input contract explicit');
ok(staticResult.velocityMeaning.includes('not separated'),'apparent velocity limitation explicit');
for(let axis=0;axis<3;axis++)close(staticResult.position[axis],auto([4,0,0])[axis],.003,'PnP position is relative, not an engine map position');
const arc=arcError(staticResult);close(arc.heightError,0,.0002,'independent gravity arc');
close(arc.yawError,0,.00002,'static yaw points to estimated board');close(staticResult.flightTime,arc.flight,.0001,'flight-time diagnostic');
close(staticResult.pitch,staticResult.predictedTargetPitch,.002,'static MPC follows reference');
ok(!Object.hasOwn(staticResult,'fire')&&!Object.hasOwn(staticResult,'shoot'),'no firing action output');
close(staticResult.planningTime,staticResult.time,1e-10,'zero-delay planning time');

// A world-static board viewed by a translating observer and an oppositely
// translating board viewed by a stationary observer produce identical packets.
// The algorithm must not pretend to identify which entity moved.
const translating=[],equivalent=[];
for(let seq=1;seq<=120;seq++){
  const observer=[1+seq*.003,.6+seq*.0004,1+seq*.001],center=[5,.6,1];
  const a=frame(seq,center,observer,{prediction:prediction()}),relative=sub(center,observer);
  const b=frame(seq,relative,[0,0,0],{prediction:prediction()});
  for(let point=0;point<4;point++)for(let axis=0;axis<2;axis++)
    close(a.armors[0].points[point][axis],b.armors[0].points[point][axis],1e-9,'independent relative projection is indistinguishable');
  translating.push(a);equivalent.push(b);
}
const moving=run(translating),sameInputs=run(equivalent),last=moving.at(-1);
ok(last.valid&&last.status==='tracking','relative motion keeps tracking');
ok(norm(last.velocity)>.1,'observer motion remains apparent relative velocity, no hidden ego separation');
for(let i=0;i<moving.length;i++){
  const a={...moving[i]},b={...sameInputs[i]};delete a.processingMs;delete b.processingMs;
  assert.deepEqual(a,b);checks++;
}
const profile=JSON.parse(fs.readFileSync(path.join(path.dirname(executable),'hit-calibration.json'),'utf8'));
if(profile.conditions?.domain!=='whugamaster-original-input-v2'||profile.conditions?.workerBuild!==last.build)
  ok(last.quality.calibrated===false&&last.quality.probability===null,'old calibration cannot validate new input semantics');

const targetFrames=[];
for(let seq=1;seq<=100;seq++)targetFrames.push(frame(seq,[5,.6,1+seq*.004],[1,.6,1],{prediction:prediction(.1)}));
const predicted=run(targetFrames).at(-1),trackingOnly=run(targetFrames.map(({prediction,...f})=>f)).at(-1);
ok(predicted.valid,'moving relative target plannable');
ok(predicted.predictedTargetYaw>Math.atan2(-predicted.position[1],predicted.position[0])+.002,'original Target motion prediction retained');
assert.deepEqual(predicted.position,trackingOnly.position);checks++;
assert.deepEqual(predicted.velocity,trackingOnly.velocity);checks++;
close(predicted.planningTime,predicted.time+.1,1e-10,'delay accounted once in planningTime');
ok(Number.isFinite(predicted.quality.referenceYawRate)&&Number.isFinite(predicted.quality.referencePitchRate),'same-reference trajectory derivatives exported');
ok(predicted.quality.rateSource==='original-reference-trajectory-derivative','reference derivative not labelled MPC execution rate');

const unreachable=run([frame(1,[80,.6,1],[1,.6,1],{prediction:prediction()})])[0];
ok(!unreachable.valid&&unreachable.predictionStatus==='unsolvable','unreachable arc rejected');
ok(!Object.hasOwn(unreachable,'yaw')&&!Object.hasOwn(unreachable,'pitch'),'unsolvable direction absent');
const bad=[];
for(const patch of [{gravity:0},{speed:27},{delaySeconds:.6},{origin:[0,0,0]},{ownVelocity:[0,0,0]}])bad.push(frame(1,undefined,undefined,{prediction:{...prediction(),...patch}}));
for(const field of ['observer','ownVelocity','targetPosition','futurePath','position'])bad.push(frame(1,undefined,undefined,{[field]:{position:[0,0,0]},prediction:prediction()}));
const hiddenCamera=frame(1);hiddenCamera.camera={...camera,position:[0,0,0]};bad.push(hiddenCamera);
for(const field of ['id','velocity','worldPosition']){const f=frame(1);f.armors[0][field]=[0,0,0];bad.push(f);}
const rejected=run([...bad,frame(2,undefined,undefined,{prediction:prediction()})]);
for(let i=0;i<bad.length;i++)ok(rejected[i].status==='error'&&!rejected[i].valid,'unapproved input rejected, not silently ignored');
ok(rejected.at(-1).valid,'worker recovers after rejected input');
const sight=run([frame(1,[5,.8,1.3],[1,.6,1],{yaw:.2,pitch:.1})])[0];
ok(sight.valid&&!sight.predictionApplied,'legacy observation-only lab supported without position truth');
close(sight.yaw,Math.atan2(.3,4),.002,'camera rotation compensated from existing angle');
close(sight.pitch,Math.atan2(.2,Math.hypot(4,.3)),.002,'pitch compensated from existing angle');
console.log(JSON.stringify({test:'whuga-original-input-prediction',checks,passed:true,metrics:{apparentRelativeSpeed:norm(last.velocity),staticArcHeightError:arc.heightError},limitations:'No engine world position accepted; relative observations cannot uniquely separate target and observer translation.'}));
