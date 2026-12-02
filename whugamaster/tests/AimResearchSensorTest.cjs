'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {projectVisible,cameraAtScale}=require('./aim-research-runtime-v2.cjs');
const {canonicalObservation}=require('./aim-research-contract.cjs');
let checks=0;const equal=(a,b)=>{assert.deepEqual(a,b);checks++;};
const state={target:{role:3,yaw:Math.PI+.45,position:[5,0,0]},observer:{position:[0,.4,0],velocity:[0,0,0]}};
const view={yaw:0,pitch:0},options={seed:54321,frame:0,noisePixels:0,shuffle:false};
const ordinary=projectVisible(state,view,options);assert.ok(ordinary.length>=1);checks++;
const changed=structuredClone(state);changed.target.actualVelocity=[100,200,300];changed.target.future='right';changed.target.hit=999;
changed.observer.velocity=[1e9,2e9,3e9];equal(projectVisible(changed,view,options),ordinary);
for(const scale of [1,2,3]) {
  const cam=cameraAtScale(scale),armors=projectVisible(state,view,{...options,sensorCamera:cam});
  equal(armors.length,ordinary.length);
  for(let i=0;i<armors.length;i++)for(let p=0;p<4;p++)for(let a=0;a<2;a++){
    assert.ok(Math.abs((armors[i].points[p][a]+.5)/scale-.5-ordinary[i].points[p][a])<1e-10);checks++;
  }
  canonicalObservation({schema:'whuga-observation-v1',session:'1234567890abcdef1234567890abcdef',seq:1,time:0,reset:true,
    camera:cam,yaw:0,pitch:0,armors,prediction:{speed:22,gravity:9.7833,delaySeconds:0}});checks++;
}
const declared=projectVisible(state,view,{...options,geometryMode:'public-front'});
equal(new Set(declared.map(a=>a.width)).size,1);equal(declared.map(a=>a.points),ordinary.map(a=>a.points));
equal(projectVisible(state,view,{...options,dropRate:1}),[]);
equal(projectVisible(state,view,{...options,frame:95,occlusionMs:100}),[]);
assert.ok(projectVisible(state,view,{...options,frame:96,occlusionMs:100}).length);checks++;
const noise={...options,noisePixels:.5,correlatedPixels:.25,outlierPixels:1};
equal(projectVisible(state,view,noise),projectVisible(state,view,noise));
equal(projectVisible(state,view,{...options,sizeScale:1.05}).map(a=>a.points),ordinary.map(a=>a.points));
for(const a of ordinary)equal(Object.keys(a).sort(),['color','height','number','points','type','width']);
const report={passed:true,checks,scope:'sensor-only synthetic geometry/calibration stress; no RGB detector validation',
  protected:'true velocities, future tags, scoring metadata do not alter packet; public-front does not select physical face identity'};
if(process.argv[2]){fs.mkdirSync(path.dirname(process.argv[2]),{recursive:true});fs.writeFileSync(process.argv[2],JSON.stringify(report,null,2)+'\n');}
console.log(JSON.stringify(report));
