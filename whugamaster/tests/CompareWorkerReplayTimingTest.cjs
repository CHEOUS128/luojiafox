'use strict';
// Pure packet/statistics checks. Never starts any worker or timing experiment.
const assert=require('node:assert/strict'),crypto=require('node:crypto'),{legal,normalizedLine,stats,pairStatistics}=require('./CompareWorkerReplayTiming.cjs');
const p={schema:'whuga-observation-v1',session:'0123456789abcdef0123456789abcdef',seq:1,time:0,reset:true,camera:{width:640,height:360,fx:300,fy:300,cx:320,cy:180},yaw:0,pitch:0,
 armors:[{points:[[1,2],[3,2],[3,4],[1,4]],color:'blue',number:3,type:'small',width:.1463,height:.103664}],prediction:{speed:22,gravity:9.7833,delaySeconds:.03}};
assert.equal(legal(p),p);const q=structuredClone(p);q.session='fedcba9876543210fedcba9876543210';assert.equal(normalizedLine(p),normalizedLine(q));q.yaw=.001;assert.notEqual(normalizedLine(p),normalizedLine(q));
for(const mutate of [r=>r.observer={position:[0,0,0]},r=>r.prediction.origin=[0,0,0],r=>r.targetVelocity=[0,0,0],r=>r.scene='static',r=>r.armors[0].objectId=1,r=>r.armors[0].truthYaw=0,r=>r.camera.worldPosition=[0,0,0],r=>r.future=[]]){const x=structuredClone(p);mutate(x);assert.throws(()=>legal(x),/hidden field/);}
assert.deepEqual(stats([]),{n:0,mean:null,p50:null,p95:null,p99:null,min:null,max:null});const s=pairStatistics([{before:{processingMs:2,wallMs:3},after:{processingMs:1,wallMs:2}}]);assert.equal(s.processingMeanSpeedRatio,2);assert.equal(s.wallMeanSpeedRatio,1.5);assert.equal(s.processingAfterMinusBeforeMs.mean,-1);assert.equal(pairStatistics([]).processingMeanSpeedRatio,null);
console.log(JSON.stringify({passed:true,newProjectileEmissions:0,workerProcessesStarted:0,checks:'session-only normalization, changed observed input detected, eight hidden fields rejected, empty/intersection statistics retain null'}));
