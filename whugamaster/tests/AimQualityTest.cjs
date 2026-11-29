'use strict';
const assert=require('node:assert/strict');
const quality=require('../web/aim-quality.js');
const base={valid:true,featureNames:quality.featureNames,features:[.1,0,0,.04,1,0,2,0],
  referenceYaw:Math.PI-.01,referencePitch:.02,distance:4,panelWidth:.2,panelHeight:.1,
  domain:'test-only',targetNumber:3,projectileSpeed:22,gravity:9.7833};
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
console.log('PASS aim quality: actual-view projection, wrap, age, immutable basis, calibrated/unknown/domain states');
