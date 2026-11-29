'use strict';
const assert=require('node:assert/strict');
const quality=require('../web/aim-quality.js');
const base={valid:true,featureNames:quality.featureNames,features:[.1,0,0,.04,1,0,2,0],
  referenceYaw:Math.PI-.01,referencePitch:.02,distance:4,panelWidth:.2,panelHeight:.1,
  domain:'test-only',targetNumber:3,projectileSpeed:22,gravity:9.7833,futureSeconds:.24};
const view={yaw:-Math.PI+.01,pitch:.02,ageSeconds:.02};
const result=quality.evaluate(base,view);
assert.equal(result.valid,true);assert.equal(result.probability,null);
assert.ok(Math.abs(result.features[1]-Math.tan(.02)*40)<1e-9,'view error uses shortest wrap and actual shot angle');
assert.ok(Math.abs(result.features[3]-.06)<1e-12,'extra result age counted once');
assert.equal(base.features[1],0,'evaluating does not relabel a previous observation or in-flight shot');
assert.equal(quality.evaluate(base,{...view,ageSeconds:.3}).reason,'stale');
assert.equal(quality.evaluate({...base,valid:false},view).valid,false);
const model={schema:'whuga-hit-calibration-v1',validated:true,profileId:'test-only',featureNames:quality.featureNames,
  conditions:{domain:'test-only',targetNumbers:[3],speed:22,gravity:9.7833},
  mean:Array(8).fill(0),scale:Array(8).fill(1),coefficients:[0,-1,0,0,0,0,0,0],intercept:1,
  bounds:Array.from({length:8},()=>[-100,100])};
const calibrated=quality.evaluate({...base,calibration:model},view);
assert.ok(Math.abs(calibrated.probability-1/(1+Math.exp(-(1-result.features[1]))))<1e-12,
  'same frozen model evaluates the emitted angle, not a cached observation angle');
assert.equal(quality.evaluate({...base,calibration:{...model,validated:false}},view).probability,null);
const rejected=quality.evaluate({...base,calibration:{...model,validated:false,rejectionReasons:['heldout_motion_error']}},view);
assert.equal(rejected.reason,'calibration_rejected');assert.equal(rejected.probability,null);
assert.deepEqual(rejected.features,result.features,'a rejected model changes no legal feature values or aim control');
assert.equal(quality.evaluate({...base,targetNumber:7,calibration:model},view).reason,'outside_calibration');
const invalid={...model,bounds:model.bounds.map(a=>a.slice())};invalid.bounds[1]=[0,.1];
assert.equal(quality.evaluate({...base,calibration:invalid},view).reason,'outside_calibration');
assert.equal(quality.evaluate({...base,calibration:{...model,scale:Array(8).fill(0)}},view).reason,'invalid_calibration');
const mapped=quality.evaluate({...base,calibration:{...model,calibrationPoints:[[0,.1],[.5,.4],[1,.9]]}},view);
const expected=calibrated.probability<=.5?.1+.6*calibrated.probability:.4+(calibrated.probability-.5);
assert.ok(Math.abs(mapped.probability-expected)<1e-12,'PAV map shares the fixed exported knots');
assert.equal(quality.evaluate({...base,calibration:{...model,calibrationPoints:[[0,.8],[1,.2]]}},view).reason,'invalid_calibration');
assert.equal(quality.evaluate({...base,calibration:{...model,supportedProbabilityBins:[[.8,1]]}},view).reason,'insufficient_calibration_support');
assert.equal(quality.evaluate({...base,calibration:{...model,supportedProbabilityBins:[[0,1]]}},view).calibrated,true);
assert.equal(quality.evaluate({...base,features:[NaN]},view).valid,false);
const original={...base,domain:'whugamaster-original-input-v2',inputProfile:'competition-observation-v1'};
const originalView={...view,projectileRule:'world-fixed-no-motion'};
const originalModel={...model,sampleCount:100,conditions:{...model.conditions,domain:original.domain,inputProfile:original.inputProfile,projectileRule:originalView.projectileRule}};
assert.equal(quality.evaluate({...original,calibration:originalModel},originalView).calibrated,true);
assert.equal(quality.evaluate({...original,calibration:originalModel},{...originalView,projectileRule:'muzzle-relative-with-motion'}).reason,'outside_physics_profile');
assert.equal(quality.evaluate({...original,calibration:model},view).probability,null,'previous position-assisted mapping cannot authorize the original-input profile');
assert.equal(quality.evaluate({...original,inputProfile:'position-assisted',calibration:originalModel},view).reason,'outside_input_profile');
assert.equal(quality.evaluate({...original,calibration:{...originalModel,sampleCount:99}},originalView).probability,null);
// The reference uses the current evaluated error, without authorizing an
// unvalidated statistical model or changing the existing eight feature values.
assert.equal(quality.scoreKind,'aim-reference-v1');
assert.equal(result.scoreKind,quality.scoreKind);
assert.equal(rejected.referenceScore,result.referenceScore);
assert.equal(rejected.calibrated,false);
assert.equal(rejected.probability,null);
assert.equal(rejected.profileId,null);
for(const calibration of [undefined,{}, {...model,validated:false},invalid,
  {...model,scale:Array(8).fill(0)}, {...model,supportedProbabilityBins:[[.8,1]]}]){
  const q=quality.evaluate({...base,calibration},view);
  assert.equal(q.referenceScore,result.referenceScore,'model rejection/bounds cannot gate the display reference');
}
const raw=[0,0,0,.04,1,0,0,0];
const stationary=quality.referenceScore(raw,.24,0);
assert.equal(stationary.referenceScore,1,'zero error and motion burden reaches the 100% endpoint');
assert.deepEqual(stationary.referenceComponents,{e:0,m:0,phi:0});
assert.equal(quality.referenceScore([...raw.slice(0,1),.03,.04,...raw.slice(3)],.24).referenceScore,1,
  'the five-percent error deadband includes both axes');
const near=(a,b,label)=>assert.ok(Math.abs(a-b)<1e-12,label);
const error=raw.slice();error[1]=1;
near(quality.referenceScore(error,.24).referenceScore,2/3,'one normalized half-width uses the confirmed error coefficient');
const moving=raw.slice();moving[6]=3;
near(quality.referenceScore(moving,.24).referenceScore,1/1.18,'translation burden is continuous, not a motion label');
const rotating=raw.slice();rotating[7]=2;
const online=quality.referenceScore(rotating,.24,.06),saved=rotating.slice();saved[3]+=.06;
const offline=quality.referenceScore(saved,.30,0);
near(online.referenceScore,1/1.144,'rotation horizon adds display age once');
near(online.referenceComponents.phi,.6,'angular uncertainty uses futureSeconds plus additional age');
assert.deepEqual(online,offline,'online and saved evaluated features share one exact score definition');
const reverseSpin=rotating.slice();reverseSpin[7]*=-1;
assert.deepEqual(quality.referenceScore(reverseSpin,.24,.06),online,'rotation direction cannot change its magnitude penalty');
const basisRotating={...base,features:rotating,referenceYaw:0,referencePitch:0,
  referenceYawRate:.3,referencePitchRate:-.1};
const evaluated=quality.evaluate(basisRotating,{yaw:.3*.06,pitch:-.1*.06,ageSeconds:.06});
near(evaluated.features[3],.10,'published features retain the original total-age definition');
near(evaluated.referenceScore,online.referenceScore,'live projection and pure extraction agree');
assert.equal(basisRotating.features[3],.04,'evaluation cannot modify the worker basis');
for(const index of [1,2,6,7]){
  let previous=1;
  for(let step=0;step<=100;step++){
    const f=raw.slice();f[index]=step*.1;
    const score=quality.referenceScore(f,.24).referenceScore;
    assert.ok(score>=0&&score<=1&&score<=previous,'each error/motion burden has a bounded monotone response');
    previous=score;
  }
}
assert.equal(quality.referenceScore(raw,.24,.16).referenceScore,1,'exactly 0.2 seconds stays valid');
assert.equal(quality.referenceScore(raw,.24,.160001).referenceReason,'stale');
assert.equal(quality.evaluate(base,{...view,ageSeconds:.160001}).referenceScore,null);
for(const futureSeconds of [undefined,NaN,Infinity,-.001]){
  const q=quality.evaluate({...base,futureSeconds},view);
  assert.equal(q.referenceScore,null,'an invalid horizon has no reference');
  assert.equal(q.referenceReason,'invalid_time');
}
for(const ageSeconds of [-.001,NaN,Infinity])
  assert.equal(quality.referenceScore(raw,.24,ageSeconds).referenceScore,null);
const negativeAge=raw.slice();negativeAge[3]=-.001;
assert.equal(quality.referenceScore(negativeAge,.24).referenceScore,null);
assert.equal(quality.evaluate({...base,features:negativeAge},view).valid,false);
for(const [key,value] of [['valid',false],['distance',0],['panelWidth',-1],['panelHeight',NaN]])
  assert.equal(quality.evaluate({...base,[key]:value},view).referenceScore,null);
assert.equal(quality.evaluate({...original,inputProfile:'position-assisted'},view).referenceScore,null);
assert.equal(quality.evaluate(base,{...view,yaw:base.referenceYaw+Math.PI}).referenceScore,null);
assert.equal(quality.referenceScore([NaN],.24).referenceScore,null);
for(const label of ['stationary','spin','fullspeed-reversal','poison']){
  const poisoned={...base,scene:label,shooterMotion:label,motion:label,targetRole:999,
    position:[999,999,999],velocity:[999,999,999],observer:{position:[999,999,999]},
    physics:{shooterVelocity:[999,999,999]},scorerOnly:{targetPosition:[999,999,999]}};
  const q=quality.evaluate(poisoned,{...view,scene:label,position:[-999,-999,-999]});
  assert.equal(q.referenceScore,result.referenceScore,'hidden labels/engine truth cannot affect the reference');
  assert.deepEqual(q.features,result.features,'the eight legal feature definitions stay unchanged');
}
const changedDiagnostics={...base,features:base.features.slice()};
changedDiagnostics.features[0]=999;changedDiagnostics.features[4]=999;changedDiagnostics.features[5]=999;
assert.equal(quality.evaluate(changedDiagnostics,view).referenceScore,result.referenceScore,
  'unused covariance, innovation and switch diagnostics are not extra hidden score terms');
console.log('PASS aim quality: projection/calibration preserved; aim-reference-v1 endpoint, monotonicity, bounds, age-once, unknown and hidden-input negative controls');
