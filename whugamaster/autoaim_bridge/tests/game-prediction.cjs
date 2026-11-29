'use strict';
// Independent local-process tests. No game room, network or hardware is started.
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const path=require('node:path');
const executable=path.resolve(process.env.WHUGA_WORKER_EXE||path.join(__dirname,'../bin/whuga-autoaim-game.exe'));
const camera={width:960,height:540,fx:600,fy:600,cx:480,cy:270};
const schema='whuga-observation-v1', session='1234567890abcdef1234567890abcdef';
const speed=22, gravity=9.7833;
let checks=0;
function ok(condition,message){assert.ok(condition,message);checks++;}
function close(value,expected,tolerance,message){ok(Math.abs(value-expected)<=tolerance,`${message}: ${value} vs ${expected}`);}
function norm(value){return Math.hypot(...value);}
function sub(a,b){return a.map((v,i)=>v-b[i]);}
function auto(game){return [game[0],-game[2],game[1]];}
// Upright panel lies in a fixed game X plane. This projection never supplies
// target world coordinates to the worker, only visible four-point pixels.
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
function frame(seq,center=[5,.6,1],observer=[1,.6,1],extra={}){
  const yaw=extra.yaw??0,pitch=extra.pitch??0;
  return {schema,session,seq,time:seq*.02,reset:seq===1,camera,yaw,pitch,
    observer:{position:observer},armors:[observation(center,observer,yaw,pitch)],...extra};
}
function prediction(origin=[1,.6,1],delaySeconds=0){return {speed,gravity,delaySeconds,origin};}
function run(frames){
  const result=spawnSync(executable,{input:frames.map(f=>typeof f==='string'?f:JSON.stringify(f)).join('\n')+'\n',encoding:'utf8',timeout:30000,maxBuffer:12*1024*1024,windowsHide:true});
  assert.ifError(result.error);assert.equal(result.status,0,result.stderr);
  const output=result.stdout.trim().split(/\r?\n/).map(line=>JSON.parse(line));
  assert.equal(output.length,frames.length,result.stdout+'\n'+result.stderr);
  return output;
}
// Verify the returned angles against the independently integrated gravity arc,
// rather than reproducing the quadratic used by tools::Trajectory.
function arcError(result,origin){
  const target=result.armors.reduce((best,v)=>norm(sub(v,auto(origin)))<norm(sub(best,auto(origin)))?v:best);
  const delta=sub(target,auto(origin));
  const planar=Math.hypot(delta[0],delta[1]);
  const flight=planar/(speed*Math.cos(result.predictedTargetPitch));
  const height=speed*Math.sin(result.predictedTargetPitch)*flight-gravity*flight*flight/2;
  return {heightError:height-delta[2],yawError:Math.atan2(-delta[1],delta[0])-result.predictedTargetYaw,flight};
}

const staticResult=run([frame(1,undefined,undefined,{prediction:prediction()})])[0];
ok(staticResult.valid&&staticResult.predictionApplied&&staticResult.planControl,'original Planner controls the virtual angle');
ok(staticResult.source==='luojiafox-cpp-game-geometry-planner','source explicitly identifies Planner');
ok(staticResult.coordinateFrame==='fixed-auto-world','world mode is explicit');
for(let axis=0;axis<3;axis++)close(staticResult.position[axis],auto([5,.6,1])[axis],.003,'world PnP position');
ok(staticResult.pitch>0,'gravity requires positive game optical elevation');
const arc=arcError(staticResult,[1,.6,1]);
close(arc.heightError,0,.0002,'predicted angle satisfies game gravity arc');
close(arc.yawError,0,.00002,'predicted yaw points toward selected game panel');
close(staticResult.flightTime,arc.flight,.0001,'wrapper flight-time diagnostic agrees with independent motion');
close(staticResult.pitch,staticResult.predictedTargetPitch,.002,'static MPC control follows original target angle');
ok(!Object.hasOwn(staticResult,'fire')&&!Object.hasOwn(staticResult,'shoot'),'no firing input/output');

// Observer moves while the target is fixed in world space. Its inferred world
// velocity must remain near zero, even though its camera-relative pixels move.
const movingFrames=[];
for(let seq=1;seq<=120;seq++){
  const observer=[1+seq*.003,.6+seq*.0004,1+seq*.001];
  movingFrames.push(frame(seq,[5,.6,1],observer,{prediction:prediction(observer)}));
}
const moving=run(movingFrames),last=moving.at(-1);
ok(last.valid&&last.status==='tracking','moving observer retains the original tracker');
close(norm(last.velocity),0,.015,'observer translation is not target velocity');
for(let axis=0;axis<3;axis++)close(last.position[axis],auto([5,.6,1])[axis],.008,'fixed target stays fixed in world');
const movingArc=arcError(last,movingFrames.at(-1).prediction.origin);
close(movingArc.heightError,0,.002,'moving observer uses current game emission origin');
close(movingArc.yawError,0,.001,'moving observer predicted yaw');

// Request/observation origins are intentionally different. The visible pixels
// belong to the old camera, while prediction is relative to the new origin.
const shiftedOrigin=[2,.8,1.8];
const shifted=run([frame(1,undefined,undefined,{prediction:prediction(shiftedOrigin)})])[0];
ok(shifted.valid,'separate emission origin accepted');
const shiftedArc=arcError(shifted,shiftedOrigin);
close(shiftedArc.heightError,0,.0002,'emission origin height is subtracted once');
close(shiftedArc.yawError,0,.00002,'emission origin lateral coordinate is subtracted once');
ok(Math.abs(shifted.predictedTargetYaw-staticResult.predictedTargetYaw)>.1,'different origin actually changes the returned direction');

// A moving virtual target reaches a different future angle than its current
// sight line; delay advances a copy and must not alter the live tracked state.
const targetFrames=[];
for(let seq=1;seq<=100;seq++)targetFrames.push(frame(seq,[5,.6,1+seq*.004],[1,.6,1],{prediction:prediction([1,.6,1],.1)}));
const movingTarget=run(targetFrames).at(-1);
ok(movingTarget.valid,'moving target remains plannable');
ok(movingTarget.predictedTargetYaw>Math.atan2(-movingTarget.position[1]-1,movingTarget.position[0]-1)+.002,'original motion prediction leads the moving target');
const trackingOnly=run(targetFrames.map(f=>{const copy={...f};delete copy.prediction;return copy;})).at(-1);
assert.deepEqual(movingTarget.position,trackingOnly.position);checks++;
assert.deepEqual(movingTarget.velocity,trackingOnly.velocity);checks++;

const unreachable=run([frame(1,[80,.6,1],[1,.6,1],{prediction:prediction()})])[0];
ok(!unreachable.valid&&unreachable.predictionStatus==='unsolvable','unreachable game arc is rejected without non-finite prediction');
ok(!Object.hasOwn(unreachable,'yaw')&&!Object.hasOwn(unreachable,'pitch'),'unreachable arc has no control direction');
const bad=[];
for(const patch of [{gravity:0},{speed:27},{delaySeconds:.6},{origin:[0,'bad',0]}])bad.push(frame(1,undefined,undefined,{prediction:{...prediction(),...patch}}));
const noObserver=frame(1,undefined,undefined,{prediction:prediction()});delete noObserver.observer;bad.push(noObserver);
const invalidObserver=frame(1);invalidObserver.observer.position=[0,0];bad.push(invalidObserver);
const badResponses=run([...bad,frame(2,undefined,undefined,{prediction:prediction()})]);
for(let i=0;i<bad.length;i++)ok(badResponses[i].status==='error'&&!badResponses[i].valid,'invalid game profile/position rejected');
ok(badResponses.at(-1).valid,'worker recovers after malformed requests');

// Regression for observer rotation and the no-prediction optical angle mode.
const observer=[1,.6,1],center=[5,.8,1.3];
const sight=run([frame(1,center,observer,{yaw:.2,pitch:.1})])[0];
ok(sight.valid&&!sight.predictionApplied,'observation mode stays available');
close(sight.yaw,Math.atan2(.3,4),.002,'world observer sight yaw');
close(sight.pitch,Math.atan2(.2,Math.hypot(4,.3)),.002,'world observer sight pitch');
console.log(JSON.stringify({test:'whuga-game-prediction',checks,passed:true,metrics:{movingObserverWorldSpeed:norm(last.velocity),staticArcHeightError:arc.heightError,movingArcHeightError:movingArc.heightError}}));
