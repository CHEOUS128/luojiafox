'use strict';
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const path=require('node:path');
const exe=path.resolve(process.env.WHUGA_WORKER_EXE||path.join(__dirname,'../bin/whuga-autoaim-game.exe'));
const f=180/Math.tan(31*Math.PI/180),camera={width:640,height:360,fx:f,fy:f,cx:319.5,cy:179.5};
function panel(x,z,angle=0){
  const width=.1463,height=.103664;
  return {color:'blue',number:3,type:'small',width,height,points:[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
    const p=[x-r*width/2*Math.sin(angle),.30+u*height/2,z+r*width/2*Math.cos(angle)];
    return [camera.cx+f*p[2]/p[0],camera.cy-f*(p[1]-.48)/p[0]];
  })};
}
function frame(seq,time,armor){return {schema:'whuga-observation-v1',session:'31415926535897932384626433832795',seq,time,reset:seq===1,camera,yaw:0,pitch:0,observer:{position:[0,.48,0]},armors:[armor]};}
function run(frames,gate){
  const p=spawnSync(exe,['--tracking=baseline',gate?'--motion-gate':'--no-motion-gate'],{input:frames.map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:15000,maxBuffer:3e6});
  assert.ifError(p.error);assert.equal(p.status,0,p.stderr);return p.stdout.trim().split(/\r?\n/).map(JSON.parse);
}
let checks=0;
function check(value,label){checks++;assert.ok(value,label);}
const dt=1/15,v=8/3;
const moving=Array.from({length:15},(_,i)=>frame(i+1,(i+1)*dt,panel(4,-1+i*v*dt)));
moving.push(frame(16,16*dt,panel(4,-1+14*v*dt-v*dt)));
const baseline=run(moving,false),motion=run(moving,true);
check(baseline.at(-2).status==='tracking'&&motion.at(-2).status==='tracking','establish identical moving tracks');
check(!baseline.at(-1).matchedThisFrame,'legacy 0.3 m gate rejects one-interval full-speed reversal');
check(motion.at(-1).matchedThisFrame,'estimated-speed gate matches the same reversal');
for(const test of [{name:'wrong phase +',x:4,angle:.78,expected:false},{name:'wrong phase -',x:4,angle:-.78,expected:false},
  {name:'far position',x:5.2,angle:0,expected:false},{name:'phase control',x:4,angle:.70,expected:true},
  {name:'position control',x:4.4,angle:0,expected:true}]){
  const frames=Array.from({length:10},(_,i)=>frame(i+1,(i+1)*.06,panel(4,0)));
  frames.push(frame(11,.9,panel(test.x,0,test.angle)));
  const output=run(frames,true);
  check(output.at(-2).status==='tracking',test.name+' starts confirmed');
  check(output.at(-1).matchedThisFrame===test.expected,test.name+' retained association bound');
}
console.log(`PASS motion association ${checks} assertions; reversal rejected before, matched after; phase and far-outlier gates preserved`);
