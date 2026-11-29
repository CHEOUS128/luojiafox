'use strict';
// Scorer-driver regression only: no worker and no engine state passed to aim.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {spawnSync}=require('node:child_process'),assert=require('node:assert/strict');
const directory=fs.mkdtempSync(path.join(os.tmpdir(),'whuga-motion-contract-'));
const compile=spawnSync(process.execPath,[path.join(__dirname,'HitRateBenchmark.cjs'),'--compile-only','--directory='+directory],{encoding:'utf8',windowsHide:true});
assert.equal(compile.status,0,compile.stderr+compile.stdout);
const {executable}=JSON.parse(compile.stdout.trim());let checks=0;
function scenario(motion,yaw){
  const commands=[{command:'init',directory,distance:5,role:3,motion:'stationary',shooterMotion:motion,seed:42}];
  for(let t=0;t<720;t++)commands.push({command:'step',yaw,pitch:0,fire:t===0});
  const result=spawnSync(executable,[],{input:commands.map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true,maxBuffer:8*1024*1024});
  assert.equal(result.status,0,result.stderr);const rows=result.stdout.trim().split(/\r?\n/).map(JSON.parse);
  for(const row of rows){checks++;assert.equal(row.error,undefined,JSON.stringify(row));}
  const emission=rows.flatMap(r=>r.events).find(e=>e.kind==='fired');checks++;assert.ok(emission);
  checks++;assert.ok(Math.abs(emission.yaw-yaw)<1e-12,'scripted drive never replaces the emitted optical axis');
  return rows.map(r=>r.state.observer.position);
}
for(const motion of ['stationary','lateral','fore-aft','diagonal']){
  const first=scenario(motion,0),second=scenario(motion,.47);
  checks++;assert.deepEqual(first,second,'exactly the same driver trajectory under different camera controllers');
  const limits=first[0].map((_,k)=>[Math.min(...first.map(p=>p[k])),Math.max(...first.map(p=>p[k]))]);
  checks++;assert.ok(limits[0][0]>=-1.35&&limits[0][1]<=1.35&&limits[2][0]>=-1.6&&limits[2][1]<=1.6,'driver stays inside the empty arena');
  checks++;assert.ok(motion==='stationary'?limits[0][0]===limits[0][1]&&limits[2][0]===limits[2][1]:Math.max(limits[0][1]-limits[0][0],limits[2][1]-limits[2][0])>1,'moving driver cannot silently remain stationary');
}
function emission(inheritMotion,motion){
  const commands=[{command:'init',directory,distance:5,role:3,motion:'stationary',shooterMotion:motion,seed:42,inheritMotion},
    {command:'step',yaw:0,pitch:0,fire:false},{command:'step',yaw:0,pitch:0,fire:true}];
  const result=spawnSync(executable,[],{input:commands.map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true});
  checks++;assert.equal(result.status,0,result.stderr);return result.stdout.trim().split(/\r?\n/).map(JSON.parse);
}
for(const motion of ['stationary','lateral']){
  const off=emission(false,motion),on=emission(true,motion),velocity=on[1].state.observer.velocity;
  const before=off[2].state.scorerSampleBall.velocity,after=on[2].state.scorerSampleBall.velocity;
  checks++;assert.deepEqual(off[2].state.observer.position,on[2].state.observer.position,'rule experiment does not change driver trajectory');
  for(const k of [0,2]){checks++;assert.ok(Math.abs((after[k]-before[k])-velocity[k])<1e-10,'inherited component comes from actual prior production movement');}
  checks++;assert.ok(Math.abs(before[0]-22)<1e-10,'production no-inheritance keeps world-axis initial speed 22');
}
console.log('Hit benchmark scripted-driver contract: '+checks+' checks passed.');
