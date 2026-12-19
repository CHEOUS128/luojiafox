'use strict';
const assert=require('node:assert/strict'),{advanceInterval,captureObservation,deliverObservation}=require('./hit-benchmark-clock.cjs');
(async()=>{
  let view={yaw:0,pitch:0},checks=0;const rate=2.4,dt=1/60;
  const control={step(start,step,timeMs){checks++;assert.ok(Math.abs(start.yaw+rate*step-rate*timeMs/1000)<1e-11);return {yaw:start.yaw+rate*step,pitch:0};}};
  for(let i=0;i<120;i++){
    const result=await advanceInterval({view,time:i*dt,dt,control,submit:async(axis,time)=>{
      checks++;assert.ok(Math.abs(axis.yaw-rate*time)<1e-11,'fired axis is sampled at interval start, never one tick in the future');return {time,yaw:axis.yaw};}});
    checks++;assert.ok(Math.abs(result.response.yaw-rate*i*dt)<1e-11);
    view=result.view;
  }
  const frame={time:2,yaw:.1,pitch:.2,observer:{position:[1,2,3]},armors:[{points:[[4,5]]}],prediction:{speed:22,gravity:9.7833,delaySeconds:0,origin:[1,2,3]}};
  const queued=captureObservation(frame,120,6);frame.time=3;frame.yaw=.9;frame.observer.position[0]=9;frame.armors[0].points[0][0]=99;
  assert.throws(()=>deliverObservation(queued,125,[7,8,9]));checks++;
  const delivered=deliverObservation(queued,126,[7,8,9]);
  for(const [actual,expected] of [[delivered.time,2],[delivered.yaw,.1],[delivered.pitch,.2],[delivered.prediction.delaySeconds,.1],[delivered.observer.position[0],1],[delivered.armors[0].points[0][0],4]]){checks++;assert.equal(actual,expected);}
  checks++;assert.deepEqual(delivered.prediction.origin,[7,8,9]);
  // The controller subtracts this same compensated duration once; only the
  // interval after the return belongs in the online quality's extra age.
  checks++;assert.equal(Math.max(0,.1-delivered.prediction.delaySeconds),0);
  checks++;assert.ok(Math.abs(2.15-2.1-.05)<1e-12);
  const strict={schema:'whuga-observation-v1',time:2,yaw:.1,pitch:.2,armors:[],prediction:{speed:22,gravity:9.7833,delaySeconds:0}};
  const strictDelivered=deliverObservation(captureObservation(strict,120,6),126);
  checks++;assert.equal(strictDelivered.prediction.delaySeconds,.1);
  checks++;assert.equal(Object.hasOwn(strictDelivered,'observer'),false);
  checks++;assert.equal(Object.hasOwn(strictDelivered.prediction,'origin'),false);
  checks++;assert.throws(()=>deliverObservation(queued,126),/Hidden position/);
  console.log('Hit benchmark timing: '+checks+' constant-angular-speed checks passed.');
})().catch(e=>{console.error(e);process.exitCode=1;});
