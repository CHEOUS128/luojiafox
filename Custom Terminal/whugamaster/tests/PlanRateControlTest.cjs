'use strict';
// A command-following diagnostic, not a projectile-hit measurement.
const assert=require('node:assert/strict');
const Controller=require('../web/aim-control.js');
function probe(blend,observationStep=.08){
  const c=new Controller({observedRateBlend:blend}),dt=1/120,rate=.45;
  let view={yaw:0,pitch:0},nextObservation=0,sum=0,count=0,maxSpeed=0;
  for(let frame=0;frame<720;frame++){
    const t=frame*dt;
    if(t+1e-9>=nextObservation){
      c.accept({inputProfile:'competition-observation-v1',planningTime:t,time:t,
        number:3,selectedArmor:0,status:'tracking',valid:true,planControl:true,
        controlEligible:true,matchedThisFrame:true,lastMatchAge:0,
        yaw:rate*t,pitch:0,yawRate:0,pitchRate:0},t*1000,{ageMs:0});
      nextObservation+=observationStep;
    }
    const before=view.yaw;view=c.step(view,dt,(t+dt)*1000);
    maxSpeed=Math.max(maxSpeed,Math.abs(view.yaw-before)/dt);
    if(t>1){sum+=Math.abs(rate*(t+dt)-view.yaw);count++;}
  }
  return {meanAngleError:sum/count,maxSpeed};
}
for(const period of [.04,.08,.12]){
  const before=probe(0,period),after=probe(.65,period);
  assert.ok(after.meanAngleError<before.meanAngleError*.7,'accepted-angle rates reduce held-command lag');
  assert.ok(after.maxSpeed<=Math.PI+1e-9,'camera speed limit is retained');
}
assert.throws(()=>new Controller({observedRateBlend:1.1}));
assert.throws(()=>new Controller({observedRateBlend:-.1}));
console.log(JSON.stringify({test:'accepted-plan-angle-rate',before:probe(0),candidate:probe(.65),passed:true,
  scope:'known reference angles and time only; camera diagnostic, not hit rate'}));
