'use strict';
// Independent game-coordinate projection; only four pixels enter the worker.
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const path=require('node:path');
const {geometry}=require('./game-body-geometry.cjs');
const exe=path.resolve(process.env.WHUGA_WORKER_EXE||path.join(__dirname,'../bin/whuga-autoaim-game.exe'));
const radians=Math.PI/180,wrap=a=>Math.atan2(Math.sin(a),Math.cos(a));
const f=180/Math.tan(31*radians);
const camera={width:640,height:360,fx:f,fy:f,cx:319.5,cy:179.5};
const frames=[],expected=[];
for(const role of [1,3,4,7]) for(const low of [false,true]) for(const board of geometry(role,low)) for(const yawDegrees of [0,179])
for(const pitchDegrees of [0,-5,10]) for(const slant of [-85,-80,-75,-30,0,30,69,75,80,85]) {
  const yaw=yawDegrees*radians,pitch=pitchDegrees*radians;
  const ray=yaw+10*radians,{width,height,centerHeight}=board;
  const observer=[2,.48,3],center=[observer[0]+4*Math.cos(ray),centerHeight,observer[2]+4*Math.sin(ray)];
  // Build the plane with its inward normal at game yaw = -auto yaw.
  const autoYaw=-ray+slant*radians;
  const projected=[[1,1],[-1,1],[-1,-1],[1,-1]].map(([s,u])=>{
    const x=center[0]-Math.sin(autoYaw)*s*width/2-observer[0];
    const z=center[2]-Math.cos(autoYaw)*s*width/2-observer[2];
    const y=center[1]+u*height/2-observer[1];
    const forward=x*Math.cos(yaw)+z*Math.sin(yaw),side=-x*Math.sin(yaw)+z*Math.cos(yaw);
    const depth=forward*Math.cos(pitch)+y*Math.sin(pitch),up=y*Math.cos(pitch)-forward*Math.sin(pitch);
    return [camera.cx+f*side/depth,camera.cy-f*up/depth];
  });
  frames.push({schema:'whuga-observation-v1',session:'abcdef1234567890abcdef1234567890',seq:1,time:.06,reset:true,
    camera,yaw,pitch,armors:[{points:projected,color:'red',number:role,type:role===1?'big':'small',width,height}]});
  expected.push({autoYaw,center:[center[0]-observer[0],-center[2]+observer[2],center[1]-observer[1]],slant,yawDegrees,pitchDegrees,role,low,board:board.name,width,height});
}
// Captured closed-loop regression: a small frontal panel and a nearly zero
// camera yaw caused all IPPE candidates to become invalid at this optical pitch.
// Regenerate its physical corners from the Catalog instead of freezing pixels.
{
  const board=geometry(3)[0],{width,height}=board,yaw=-2.7744525221072683e-10,pitch=-.009922763979464963;
  const observer=[0,.48,0],center=[4-board.radius,board.centerHeight,board.radius*Math.sin(Math.PI)];
  const right=[Math.sin(Math.PI),0,-Math.cos(Math.PI)];
  const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
    const [x,y,z]=center.map((v,k)=>v+right[k]*r*width/2+(k===1?u*height/2:0)-observer[k]);
    const forward=x*Math.cos(yaw)+z*Math.sin(yaw),depth=forward*Math.cos(pitch)+y*Math.sin(pitch);
    return [camera.cx+f*(z*Math.cos(yaw)-x*Math.sin(yaw))/depth,camera.cy-f*(y*Math.cos(pitch)-forward*Math.sin(pitch))/depth];
  });
  frames.push({schema:'whuga-observation-v1',session:'abcdef1234567890abcdef1234567890',seq:1,time:.06,reset:true,
    camera,yaw,pitch,armors:[{points,color:'red',number:3,type:'small',width,height}]});
  expected.push({autoYaw:0,center:[center[0]-observer[0],-center[2]+observer[2],center[1]-observer[1]],regression:'near-zero-yaw frontal closed-loop panel'});
}
// Bound each pipe batch independently: every frame resets the estimator, so no
// temporal state needs to cross these geometry cases.
const results=[];
for(let start=0;start<frames.length;start+=120){
  const run=spawnSync(exe,{input:frames.slice(start,start+120).map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:8e6});
  assert.ifError(run.error);assert.equal(run.status,0,`pose batch ${start}: ${run.stderr}`);
  results.push(...run.stdout.trim().split(/\r?\n/).map(JSON.parse));
}
assert.equal(results.length,frames.length);
let maxPoseError=0,maxPositionError=0;
for(let i=0;i<results.length;i++) {
  const o=results[i],e=expected[i];
  assert.ok(o.valid,JSON.stringify({e,o}));
  const angle=Math.atan2(o.center[1]-o.position[1],o.center[0]-o.position[0]);
  const error=Math.abs(wrap(angle-e.autoYaw))/radians;
  const position=Math.hypot(...o.position.map((x,k)=>x-e.center[k]));
  maxPoseError=Math.max(maxPoseError,error);maxPositionError=Math.max(maxPositionError,position);
  assert.ok(error<1,`side-panel pose flipped: ${error}deg ${JSON.stringify(e)}`);
  assert.ok(position<.01,`panel position: ${position}m`);
}
console.log(`Game pose: ${results.length} poses passed; max yaw error ${maxPoseError.toFixed(3)}deg, position ${(maxPositionError*1000).toFixed(2)}mm.`);
