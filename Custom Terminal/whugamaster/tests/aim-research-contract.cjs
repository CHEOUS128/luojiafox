'use strict';
// Research-only boundary. The caller must supply an observation, never a Game
// object or a scoring envelope. Unknown fields are errors, not silently erased.
const assert=require('node:assert/strict');
const FRAME=['schema','session','seq','time','reset','camera','yaw','pitch','armors','prediction'];
const CAMERA=['width','height','fx','fy','cx','cy'];
const ARMOR=['points','color','number','type','width','height'];
const PREDICTION=['speed','gravity','delaySeconds'];
function objectKeys(value,allowed,required=allowed) {
  assert.ok(value&&typeof value==='object'&&!Array.isArray(value),'expected a protocol object');
  for(const key of Object.keys(value))assert.ok(allowed.includes(key),'unapproved observation field: '+key);
  for(const key of required)assert.ok(Object.hasOwn(value,key),'missing observation field: '+key);
}
function finite(value,name,min=-Infinity,max=Infinity) {
  assert.ok(typeof value==='number'&&Number.isFinite(value)&&value>=min&&value<=max,'invalid '+name);
}
function assertObservationContract(frame) {
  objectKeys(frame,FRAME,FRAME.filter(key=>!['reset','prediction'].includes(key)));
  assert.equal(frame.schema,'whuga-observation-v1');
  assert.match(frame.session,/^[a-fA-F0-9]{32}$/);
  assert.ok(Number.isInteger(frame.seq)&&frame.seq>=0&&frame.seq<=2147483647,'invalid sequence');
  finite(frame.time,'capture time',0,86400);
  finite(frame.yaw,'yaw',-1000*Math.PI,1000*Math.PI);
  finite(frame.pitch,'pitch',-Math.PI/2,Math.PI/2);
  if(Object.hasOwn(frame,'reset'))assert.equal(typeof frame.reset,'boolean');
  objectKeys(frame.camera,CAMERA);
  finite(frame.camera.width,'image width',1,16384);finite(frame.camera.height,'image height',1,16384);
  for(const key of ['fx','fy'])finite(frame.camera[key],key,.001,10000000);
  for(const key of ['cx','cy'])finite(frame.camera[key],key,-32768,32768);
  assert.ok(Array.isArray(frame.armors)&&frame.armors.length<=64,'invalid armor list');
  for(const armor of frame.armors) {
    objectKeys(armor,ARMOR);
    assert.ok(['red','blue'].includes(armor.color),'invalid color');
    assert.ok([1,2,3,4,5,7,8,9].includes(armor.number),'invalid number');
    assert.ok(['small','big'].includes(armor.type),'invalid type');
    finite(armor.width,'nominal armor width',.0001,10);finite(armor.height,'nominal armor height',.0001,10);
    assert.ok(Array.isArray(armor.points)&&armor.points.length===4,'four physical points required');
    for(const point of armor.points) {
      assert.ok(Array.isArray(point)&&point.length===2,'point must be [u,v]');
      for(const coordinate of point)finite(coordinate,'pixel coordinate',-100000,100000);
    }
  }
  if(Object.hasOwn(frame,'prediction')) {
    objectKeys(frame.prediction,PREDICTION);
    finite(frame.prediction.speed,'public muzzle speed',22,22);
    finite(frame.prediction.gravity,'public gravity',9.7833,9.7833);
    finite(frame.prediction.delaySeconds,'elapsed prediction delay',0,.5);
  }
  return frame;
}
function armorKey(armor) {
  // No persistent engine identities or scene ordering. All comparisons use
  // exactly the same legal observation fields that the worker receives.
  const centroid=armor.points.reduce((sum,p)=>[sum[0]+p[0]/4,sum[1]+p[1]/4],[0,0]);
  return [...centroid,...armor.points.flat(),armor.number,armor.width,armor.height,armor.color,armor.type];
}
function compareKey(a,b) {
  for(let i=0;i<a.length;i++) {
    if(a[i]===b[i])continue;
    return a[i]<b[i]?-1:1;
  }
  return 0;
}
function canonicalObservation(frame) {
  assertObservationContract(frame);
  const copy=structuredClone(frame);
  copy.armors.sort((a,b)=>compareKey(armorKey(a),armorKey(b)));
  return copy;
}
function semanticOutput(output) {
  // Only wall-clock diagnostic costs are omitted. Status, estimates, Planner
  // choice, references, quality, sequence and capture time remain compared.
  const copy=structuredClone(output);
  for(const key of ['processingMs','stageTimingMs','stageTimingsMs'])delete copy[key];
  return copy;
}
module.exports={assertObservationContract,canonicalObservation,semanticOutput};
