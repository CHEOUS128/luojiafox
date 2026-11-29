'use strict';
// Offline virtual-game observations only. No room, network, hardware or hidden
// target state is sent to the worker. The known trajectory is only a test oracle.
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const path=require('node:path');
const fs=require('node:fs');
const {geometry}=require('./game-body-geometry.cjs');
const standard=geometry(3),spinPeriod=Number(fs.readFileSync(path.resolve(__dirname,'../../src/VehicleContact.cs'),'utf8').match(/SpinPeriodSeconds\s*=\s*([\d.]+)/)?.[1]);
assert.ok(Number.isFinite(spinPeriod)&&spinPeriod>0,'game spin period is required');
const spinRate=2*Math.PI/spinPeriod,panelY=standard[0].centerHeight;
const executable=path.resolve(process.env.WHUGA_WORKER_EXE||path.join(__dirname,'../bin/whuga-autoaim-game.exe'));
const camera={width:640,height:360,fx:360/(2*Math.tan(31*Math.PI/180)),fy:360/(2*Math.tan(31*Math.PI/180)),cx:319.5,cy:179.5};
const observer=[0,.48,0],session='31415926535897932384626433832795';
let checks=0;
function ok(value,message){assert.ok(value,message);checks++;}
function close(actual,expected,tolerance,message){ok(Math.abs(actual-expected)<=tolerance,`${message}: ${actual} vs ${expected}`);}
function dist(a,b){return Math.hypot(...a.map((v,i)=>v-b[i]));}
function project(p){return [camera.cx+camera.fx*(p[2]-observer[2])/(p[0]-observer[0]),camera.cy-camera.fy*(p[1]-observer[1])/(p[0]-observer[0])];}
function panel(center,theta=0,width=standard[0].width,height=standard[0].height,role=3){
  const right=[-Math.sin(theta),0,Math.cos(theta)];
  return {points:[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>project([center[0]+r*width*right[0]/2,center[1]+u*height/2,center[2]+r*width*right[2]/2])),color:'blue',number:role,type:role===1?'big':'small',width,height};
}
function frame(seq,time,armors){return {schema:'whuga-observation-v1',session,seq,time,reset:seq===1,camera,yaw:0,pitch:0,armors};}
function run(frames){
  const process=spawnSync(executable,{input:frames.map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:30000,maxBuffer:16*1024*1024});
  assert.ifError(process.error);assert.equal(process.status,0,process.stderr);
  const output=process.stdout.trim().split(/\r?\n/).map(JSON.parse);
  ok(output.length===frames.length,'one result per observation');
  ok(output.every(o=>o.status!=='error'),'no worker errors');
  return output;
}
function confirm(output,frames,label){
  const index=output.findIndex(o=>o.status==='tracking');
  ok(index>=2,`${label}: at least three observations before confirmation`);
  ok(frames[index].time-frames[0].time>=.12-1e-7,`${label}: at least 120 ms before confirmation`);
  ok(output.slice(index).every(o=>o.status==='tracking'),`${label}: retains moving target without false resets`);
}
const summaries=[];
// A 1 m/s target must remain 1 m/s at the game's cadence, including intervals
// just beyond the old unconditional 100 ms reset boundary.
for(const dt of [.012,.02,.06,.1,.12]){
  const frames=Array.from({length:Math.ceil(3/dt)},(_,i)=>frame(i+1,(i+1)*dt,[panel([4,panelY,-.8+(i+1)*dt])]));
  const out=run(frames),last=out.at(-1);
  confirm(out,frames,`dt=${dt}`);
  close(last.velocity[0],0,.08,`dt=${dt}: no invented longitudinal velocity`);
  close(last.velocity[1],-1,.08,`dt=${dt}: apparent lateral velocity uses seconds`);
  close(last.velocity[2],0,.04,`dt=${dt}: no invented vertical velocity`);
  ok(dist(last.position,[4,.8-frames.at(-1).time,panelY-observer[1]])<.12,`dt=${dt}: observed relative plate position remains accurate`);
  summaries.push({scenario:'constant velocity',dt,velocity:last.velocity,firstTracking:out.find(o=>o.status==='tracking').time});
}
// Irregular render/network intervals must not change the units of velocity.
{
  const pattern=[.04,.12,.08,.16,.06,.1,.02,.14],frames=[];
  let time=0;for(let i=0;time<3;i++){time+=pattern[i%pattern.length];frames.push(frame(i+1,time,[panel([4,panelY,-.8+time])]));}
  const out=run(frames);confirm(out,frames,'irregular cadence');
  close(out.at(-1).velocity[1],-1,.08,'irregular cadence: 1 m/s remains 1 m/s');
  summaries.push({scenario:'irregular cadence',velocity:out.at(-1).velocity});
}
// Translating both observer and target leaves exactly the same visible image.
// Tracking must not depend on the arbitrary map origin (including crossing it).
{
  const frames=Array.from({length:30},(_,i)=>frame(i+1,(i+1)*.1,[panel([4,panelY,-.8+(i+1)*.05])]));
  const base=run(frames);
  const initialObserver=observer.slice();
  for(const shift of [[-4,-panelY,0],[10,0,-6]]){
    observer.splice(0,3,...initialObserver.map((v,i)=>v+shift[i]));
    const shiftedFrames=Array.from({length:30},(_,i)=>frame(i+1,(i+1)*.1,[panel([4+shift[0],panelY+shift[1],-.8+(i+1)*.05+shift[2]])]));
    const shifted=run(shiftedFrames);
    for(let i=0;i<base.length;i++){
      ok(shifted[i].status===base[i].status,'translated scene retains the same tracking state');
      ok(dist(shifted[i].position,base[i].position)<.002,'same visible relative geometry does not reveal the hidden map origin');
      ok(dist(shifted[i].velocity,base[i].velocity)<.002,'translated map does not change velocity');
    }
  }
  observer.splice(0,3,...initialObserver);
  summaries.push({scenario:'map translation invariance',translations:2,includesTargetCrossingMapOrigin:true});
}
// Grace is measured from the last accepted observation in seconds. A gap of
// 180 ms is a prediction grace period, not 15 slow frames of blind tracking.
for(const dt of [.02,.06,.1,.12]){
  const frames=[],lastVisible=1.2;
  for(let i=1;i<=Math.ceil(2/dt);i++){const t=i*dt;frames.push(frame(i,t,t<=lastVisible+1e-8?[panel([4,panelY,0])]:[]));}
  const out=run(frames),lastSeen=frames.filter(f=>f.armors.length).at(-1).time;
  for(let i=0;i<out.length;i++){
    if(frames[i].time<=lastSeen+1e-8)continue;
    const age=frames[i].time-lastSeen;
    ok(out[i].status===(age<=.18+1e-8?'temp_lost':'lost'),`dt=${dt}: loss status reflects elapsed ${age.toFixed(3)} s`);
    if(Object.hasOwn(out[i],'matchedThisFrame'))ok(!out[i].matchedThisFrame,'missing observation is not reported matched');
    if(typeof out[i].lastMatchAge==='number')close(out[i].lastMatchAge,age,2e-6,'last match age uses observation time');
  }
  summaries.push({scenario:'loss timeout',dt,lastSeen,firstLost:out.find(o=>o.time>lastSeen&&o.status==='lost').time});
}
// Longer discontinuities discard the old motion estimate and require a fresh
// confirmation, rather than treating one new image as a settled lock.
{
  const times=[.06,.12,.18,.24,.72,.78,.84];
  const out=run(times.map((time,i)=>frame(i+1,time,[panel([4,panelY,0])])));
  ok(out[3].status==='tracking','initial observations establish a track');
  ok(out[4].status==='detecting','long pause returns to confirmation');
  ok(out[5].status==='detecting','one follow-up cannot complete confirmation');
  ok(out[6].status==='tracking','three observations over 120 ms restore tracking');
}
// Exact role-3 game panel radii and dark inset sizes. Only front-facing,
// sufficiently large corner quads are provided; no plate IDs are disclosed.
function spinning(center,phase,role=3,low=false){
  const plates=[],panels=geometry(role,low);
  for(let i=0;i<4;i++){
    const theta=phase+i*Math.PI/2,n=[Math.cos(theta),0,Math.sin(theta)];
    const {radius,width,height}=panels[i];
    const p=[center[0]-radius*n[0],center[1],center[2]-radius*n[2]];
    if(n.reduce((sum,v,k)=>sum+v*(p[k]-observer[k]),0)<=0)continue;
    const armor=panel(p,theta,width,height,role);
    if(armor.points.some((p,k)=>Math.hypot(p[0]-armor.points[(k+1)%4][0],p[1]-armor.points[(k+1)%4][1])<2))continue;
    plates.push(armor);
  }
  return plates;
}
for(const dt of [.02,.06,.1,.12,.2]){
  const frames=[];
  for(let i=1;i<=Math.ceil(6/dt);i++){const time=i*dt;frames.push(frame(i,time,spinning([4,standard[0].centerHeight,0],time*spinRate+.1)));}
  const out=run(frames);confirm(out,frames,`spin dt=${dt}`);
  const steady=out.filter(o=>o.time>=1);
  const error=Math.max(...steady.map(o=>dist(o.center,[4,0,standard[0].centerHeight-observer[1]]))),speed=Math.max(...steady.map(o=>Math.hypot(...o.velocity)));
  ok(error<.15,`spin dt=${dt}: switching visible plates does not move vehicle center (${error})`);
  ok(speed<.35,`spin dt=${dt}: stationary rotating vehicle has near-zero translation (${speed})`);
  summaries.push({scenario:'stationary spin',dt,maxCenterError:error,maxSpeed:speed});
}
// Movement reversals with rotation starting and stopping caused >10 m/s false
// estimates and long lost-target excursions before the game adaptation.
for(const dt of [.06,.1,.12]){
  const frames=[],truth=[];
  for(let i=1;i<=Math.ceil(6/dt);i++){
    const time=i*dt,center=[4,standard[0].centerHeight,Math.sin(time)],phase=spinRate*Math.max(0,Math.min(time-1,2));
    frames.push(frame(i,time,spinning(center,phase+.1)));truth.push([4,-Math.sin(time),standard[0].centerHeight-observer[1]]);
  }
  const out=run(frames);confirm(out,frames,`spin transitions dt=${dt}`);
  const error=Math.max(...out.map((o,i)=>dist(o.center,truth[i]))),speed=Math.max(...out.map(o=>Math.hypot(...o.velocity)));
  ok(error<.5,`transitions dt=${dt}: center remains on the target (${error})`);
  ok(speed<2,`transitions dt=${dt}: bounded physical speed (${speed})`);
  summaries.push({scenario:'spin and reversals',dt,maxCenterError:error,maxSpeed:speed});
}
for(const role of [4,7]){
  const panels=geometry(role,true),standing=geometry(role,false),frames=[],dt=.06;
  for(let i=0;i<4;i++){
    close(panels[i].width,standing[i].width,1e-12,'low stance preserves rigid panel width');
    close(panels[i].height,standing[i].height,1e-12,'low stance preserves rigid panel height');
  }
  for(let i=1;i<=100;i++)frames.push(frame(i,i*dt,spinning([4,panels[0].centerHeight,role===7?.8*Math.sin(i*dt):0],.1,role,true)));
  const out=run(frames);confirm(out,frames,`role ${role} low stance without Q`);
  const error=Math.max(...out.map((o,i)=>dist(o.center,[4,role===7?-.8*Math.sin((i+1)*dt):0,panels[0].centerHeight-observer[1]])));
  ok(error<.15,`role ${role}: rigid low panel world centre remains accurate (${error})`);
  summaries.push({scenario:'rigid low posture, no Q',role,maxCenterError:error,geometry:panels});
}
console.log(JSON.stringify({checks,spinPeriodSeconds:spinPeriod,summaries},null,2));
