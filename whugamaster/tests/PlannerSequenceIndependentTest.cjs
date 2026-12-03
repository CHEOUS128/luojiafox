'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const candidateFile=path.resolve(process.argv[2]),out=path.resolve(process.argv[3]),Sequence=require(candidateFile),Legacy=require('../web/aim-control.js');
let checks=0,maxLinearDifference=0;const yes=(value,message)=>{assert.ok(value,message);checks++;};
function packet(time=10,delay=.03){return {valid:true,status:'tracking',controlEligible:true,planControl:true,matchedThisFrame:true,
  lastMatchAge:0,inputProfile:'competition-observation-v1',time,predictionDelaySeconds:delay,planningTime:time+delay,
  yaw:.02,pitch:.01,yawRate:.08,pitchRate:-.03,number:3,selectedArmor:0,
  planSequence:{schema:'whuga-estimated-plan-sequence-v1',referenceTime:time+delay,dt:.01,validUntilSeconds:.4,
    samples:Array.from({length:41},(_,i)=>[.02+.08*i*.01,.01-.03*i*.01,.08,-.03])}};}
for(const age of [0,.02,.05,.08])for(const dt of [1/120,1/60,1/30]){
 const p=packet(),a=new Sequence(),b=new Legacy(),q=structuredClone(p);delete q.planSequence;
 a.accept(p,1000,{ageMs:(age+.03)*1000});b.accept(q,1000,{ageMs:(age+.03)*1000});
 const av=a.step({yaw:0,pitch:0},dt,1000+dt*1000),bv=b.step({yaw:0,pitch:0},dt,1000+dt*1000);
 const error=Math.max(Math.abs(av.yaw-bv.yaw),Math.abs(av.pitch-bv.pitch));maxLinearDifference=Math.max(maxLinearDifference,error);
 yes(error<1e-12,'Linear sequence agrees with old same-time interpolation');
}
for(let i=0;i<20;i++){
 const age=i*.004,first=packet(),second=packet(10.02,.01),a=new Sequence(),b=new Sequence();
 a.accept(first,1000,{ageMs:(age+.03)*1000});b.accept(second,1000,{ageMs:(age+.01)*1000});
 const x=a.step({yaw:0,pitch:0},1/60,1016.6666666667),y=b.step({yaw:0,pitch:0},1/60,1016.6666666667);
 yes(Math.abs(x.yaw-y.yaw)<1e-12&&Math.abs(x.pitch-y.pitch)<1e-12,'Capture/compensation equivalent representations; time counted once');
}
for(const field of ['truth','enginePosition','engineVelocity','scene','futureActualTrajectory']){
 const p=packet(),poison=structuredClone(p);poison[field]=[999,-999,'do-not-read'];
 const a=new Sequence(),b=new Sequence();a.accept(p,1000,{ageMs:50});b.accept(poison,1000,{ageMs:50});
 yes(JSON.stringify(a.step({yaw:0,pitch:0},1/60,1016.6666666667))===JSON.stringify(b.step({yaw:0,pitch:0},1/60,1016.6666666667)),'Controller ignores unrelated scoring envelope '+field);
}
for(const mutate of [p=>p.planSequence.referenceTime+=.1,p=>p.planSequence.samples.pop(),p=>p.planSequence.samples[5][1]=NaN,p=>p.planSequence.dt=.02]){
 const p=packet();mutate(p);const a=new Sequence();a.accept(p,1000,{ageMs:50});yes(!a.active&&a.state.reason==='invalid_sequence','Malformed sequence rejected');
}
const controller=new Sequence();controller.accept(packet(),1000,{ageMs:50});controller.accept({...packet(),status:'lost',valid:false},1010,{ageMs:60});yes(!controller.active,'Lost target resets reference');
const expired=new Sequence();expired.accept(packet(),1000,{ageMs:50});expired.step({yaw:0,pitch:0},1/60,1500);yes(!expired.active,'Old sequence expires under original freshness limit');
const result={passed:true,checks,maxLinearDifference,candidateFile,candidateSha256:createHash('sha256').update(fs.readFileSync(candidateFile)).digest('hex'),
  newProjectileEmissions:0,meaning:'Independent controller-time and input-isolation checks; estimated sequence samples are not real future motion, and no hit-rate conclusion follows.'};
fs.mkdirSync(out,{recursive:true});fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));
