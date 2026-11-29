'use strict';
// Independent worker input probes only. No Game instance or projectile is created.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process'),extract=require('./geometry-features.cjs');
const root='C:/Users/CH/Desktop/robot记录/luojiafox/whugamaster';
const task=path.resolve(__dirname,'..'),worker=path.join(task,'candidate/autoaim_bridge/bin/whuga-autoaim-game.exe');
const {geometry}=require(path.join(root,'autoaim_bridge/tests/game-body-geometry.cjs'));
const quality=require(path.join(root,'web/aim-quality.js')),panels=geometry(3);
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5},cases=[];
for(const scene of ['stationary','translation','spin','moving-observer'])for(const delay of [0,.05,.1]){
  const frames=[];
  for(let seq=1;seq<=80;seq++){
    const time=seq*.04,observer=scene==='moving-observer'?[.1*Math.sin(time),.48,.4*time]:[0,.48,0];
    const center=scene==='translation'?[5+.15*time,0,.25*time]:[5,0,0],phase=Math.PI+(scene==='spin'?time*2*Math.PI/3:.1);
    const yaw=Math.atan2(center[2]-observer[2],center[0]-observer[0]),pitch=-.025;
    const cy=Math.cos(yaw),sy=Math.sin(yaw),cp=Math.cos(pitch),sp=Math.sin(pitch),armors=[];
    for(let i=0;i<4;i++){
      const p=panels[i],a=phase+i*Math.PI/2,n=[Math.cos(a),0,Math.sin(a)],right=[Math.sin(a),0,-Math.cos(a)];
      const position=[center[0]+p.radius*n[0],p.centerHeight,center[2]+p.radius*n[2]];
      if(n.reduce((s,v,k)=>s+v*(observer[k]-position[k]),0)<=0)continue;
      const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
        const [x,y,z]=position.map((v,k)=>v+right[k]*r*p.width/2+(k===1?u*p.height/2:0)-observer[k]);
        const f=x*cy+z*sy,d=f*cp+y*sp;
        return [camera.cx+camera.fx*(z*cy-x*sy)/d,camera.cy-camera.fy*(y*cp-f*sp)/d];
      });
      if(points.every(p=>p[0]>=0&&p[0]<640&&p[1]>=0&&p[1]<360))armors.push({points,color:'blue',number:3,type:'small',width:p.width,height:p.height});
    }
    frames.push({schema:'whuga-observation-v1',session:'aabbccddeeff00112233445566778899',seq,time,reset:seq===1,camera,yaw,pitch,armors,prediction:{speed:22,gravity:9.7833,delaySeconds:delay}});
  }
  cases.push({scene,delay,frames});
}
let checks=0,valid=0,maxError=Array(5).fill(0),maxHorizonError=0;const rows=[],summaries=[];
for(const c of cases){
  const run=spawnSync(worker,{input:c.frames.map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true,maxBuffer:20e6,timeout:30000});
  assert.ifError(run.error);assert.equal(run.status,0,run.stderr);
  const results=run.stdout.trim().split(/\r?\n/).map(JSON.parse);assert.equal(results.length,c.frames.length);let count=0;
  results.forEach((out,i)=>{
    assert.notEqual(out.status,'error');if(!out.quality?.valid)return;
    const basis=out.quality,frame=c.frames[i];
    const q=quality.evaluate(basis,{yaw:frame.yaw,pitch:frame.pitch,ageSeconds:0,projectileRule:'muzzle-relative-with-motion'});
    const record={quality:q,observation:frame,output:{status:out.status,coordinateFrame:out.coordinateFrame,
      center:out.center,velocity:out.velocity,flightTime:out.flightTime,predictionDelaySeconds:out.predictionDelaySeconds},
      evaluation:{estimatedImpactPosition:basis.predictedImpactPosition}};
    const a=extract.online(basis),b=extract.offline(record);assert.ok(a&&b);
    a.forEach((v,k)=>{maxError[k]=Math.max(maxError[k],Math.abs(v-b[k]));assert.ok(Math.abs(v-b[k])<1e-9);checks++;});
    maxHorizonError=Math.max(maxHorizonError,Math.abs(basis.futureSeconds-out.flightTime-out.predictionDelaySeconds));
    assert.ok(Math.abs(basis.futureSeconds-out.flightTime-out.predictionDelaySeconds)<1e-12);checks++;
    const poison=structuredClone(record);Object.assign(poison,{scene:'poison',shooterMotion:'poison',distance:999,targetRole:999,
      physics:{shooterVelocity:[999,999,999]},position:[999,999,999],velocity:[999,999,999]});
    poison.evaluation.scorerOnly={observer:{position:[999,999,999]},target:{position:[999,999,999]}};
    poison.observation.observer={position:[999,999,999]};
    assert.deepEqual(extract.offline(poison),b);checks++;
    const missing=structuredClone(record);delete missing.evaluation.estimatedImpactPosition;
    assert.equal(extract.offline(missing),null);checks++;
    const nonFour=structuredClone(basis);nonFour.estimatedFutureArmorsAuto.pop();assert.equal(extract.online(nonFour),null);checks++;
    rows.push({scene:c.scene,delay:c.delay,record,onlineFeatures:a,offlineFeatures:b});count++;valid++;
  });
  assert.ok(count>=40,c.scene+' did not provide enough matched probe frames');summaries.push({scene:c.scene,delay:c.delay,inputFrames:c.frames.length,validFrames:count});
}
const report={schema:'whuga-reconstructed-geometry-equality-v1',newProjectiles:0,features:extract.names,checks,validFrames:valid,
  tolerance:1e-9,maxAbsoluteErrors:maxError,maxHorizonError,scenarios:summaries,
  sourceMeaning:'worker-derived quality geometry equals reconstruction from recorded estimated state; no engine state as features',
  limitations:'Proof uses matched four-board original-input states; unsupported or non-four-board basis returns unknown.'};
fs.writeFileSync(path.join(__dirname,'geometry-equivalence-report.json'),JSON.stringify(report,null,2)+'\n');
fs.writeFileSync(path.join(__dirname,'geometry-equivalence-cases.jsonl'),rows.map(JSON.stringify).join('\n')+'\n');
console.log(JSON.stringify(report));
