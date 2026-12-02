'use strict';
// Synthetic same-input module screen. The worker sees .packet only. Reference
// geometry and residual/position error are evaluated afterwards by this script.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {spawnSync}=require('node:child_process'),{createHash}=require('node:crypto'),{gzipSync}=require('node:zlib');
const {canonicalObservation,semanticOutput}=require('../../tests/aim-research-contract.cjs');
const root=path.resolve(__dirname,'../..');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const worker=path.resolve(option('worker',path.join(root,'autoaim_bridge/bin-research-observation/whuga-autoaim-game.exe')));
const production=path.resolve(option('production',path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
const profile=option('profile','geometry');assert.ok(['geometry','robust'].includes(profile));
const directory=path.resolve(option('directory',path.join(root,'开发记录/自瞄研究续作_20261202/geometry',...(profile==='robust'?['robust']:[]))));
const count=Number(option('frames','80'));
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
const hash=value=>createHash('sha256').update(value).digest('hex');
let seed=101;
function random(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return(seed+.5)/4294967296;}
function gaussian(){return Math.sqrt(-2*Math.log(random()))*Math.cos(2*Math.PI*random());}
function fixture(name,noise) {
  seed=101;const rows=[];
  for(let i=0;i<count;i++) {
    const x=name==='radial'?8-3.6*i/(count-1):5,z=name==='oblique'?.2:name==='smooth-motion'?.4*Math.sin(i*.08):0;
    const angle=name==='oblique'?.85:name==='yaw-jump'?(i<count/2?.2:1.0):0;
    const width=.24,height=.16;
    const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
      const px=x-r*width*Math.sin(angle)/2,pz=z+r*width*Math.cos(angle)/2;
      return [camera.cx+camera.fx*pz/px+noise*gaussian(),camera.cy-camera.fy*u*height/(2*px)+noise*gaussian()];
    });
    if(name==='corner-outlier'&&i>5&&i%17===0){points[0][0]+=4;points[0][1]-=2;}
    rows.push({packet:canonicalObservation({schema:'whuga-observation-v1',session:'1234567890abcdef1234567890abcdef',
      seq:i+1,time:(i+1)*.04,reset:i===0,camera,yaw:0,pitch:0,
      armors:[{points,color:'blue',number:3,type:'small',width,height}],prediction:{speed:22,gravity:9.7833,delaySeconds:0}}),
      scorerOnly:{observedPanel:[x,-z,0],angle}});
  }
  return rows;
}
function run(exe,args,rows) {
  const p=spawnSync(exe,['--tracking=baseline','--motion-gate',...args],{
    input:rows.map(row=>JSON.stringify(row.packet)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:128*1024*1024});
  assert.ifError(p.error);assert.equal(p.status,0,p.stderr);
  const out=p.stdout.trim().split(/\r?\n/).map(JSON.parse);assert.equal(out.length,rows.length);
  assert.ok(out.every(x=>x.status!=='error'),'worker must retain finite valid protocol results');return out;
}
function semantic(o){const c=semanticOutput(o);delete c.researchObservation;return c;}
function stat(values){const v=values.filter(Number.isFinite).sort((a,b)=>a-b);return {count:v.length,
  mean:v.length?v.reduce((s,x)=>s+x,0)/v.length:null,p50:v[Math.floor((v.length-1)*.5)]??null,
  p95:v[Math.floor((v.length-1)*.95)]??null,max:v.at(-1)??null};}
function residual(row,pose) {
  if(!pose)return null;const [x,y,z,a]=pose,{width:w,height:h}=row.packet.armors[0];
  const sign=[1,-1,-1,1],up=[1,1,-1,-1];let result=0;
  for(let i=0;i<4;i++) {
    const wx=x-Math.sin(a)*sign[i]*w/2,wy=y+Math.cos(a)*sign[i]*w/2,wz=z+up[i]*h/2;
    const u=camera.cx-camera.fx*wy/wx,v=camera.cy-camera.fy*wz/wx,p=row.packet.armors[0].points[i];
    result+=Math.hypot((u-p[0])*1280/camera.width,(v-p[1])*1024/camera.height);
  }
  return result;
}
function summary(rows,out) {
  const errors=[],costs=[],covCost=[],rawError=[];let matched=0,tracking=0;
  const totals={yawEvaluations:0,localAccepted:0,globalFallbacks:0,rawFastReturns:0,
    covarianceComputed:0,covarianceDegenerate:0,covarianceMissing:0,associationHypotheses:0,
    angleRejected:0,positionRejected:0,noMatch:0,accepted:0,mahalanobisRejected:0,
    robustUpdates:0,downweightedComponents:0,invalidInnovationCovariance:0};
  for(let i=0;i<out.length;i++) {
    const o=out[i],s=o.researchObservation,t=rows[i].scorerOnly.observedPanel;
    assert.ok(s,'research diagnostics required');
    for(const key of Object.keys(totals))totals[key]+=s[key];
    if(o.position)errors.push(Math.hypot(...o.position.map((x,k)=>x-t[k])));
    for(const pose of s.solvedPoses)rawError.push(Math.hypot(...pose.slice(0,3).map((x,k)=>x-t[k])));
    costs.push(o.processingMs);covCost.push(s.covarianceMs);
    matched+=+o.matchedThisFrame;tracking+=+(o.status==='tracking');
    for(const variance of s.usedVariance)for(const x of variance)assert.ok(Number.isFinite(x)&&x>0,'finite positive R diagonal');
  }
  return {frames:rows.length,matched,tracking,...totals,trackedPositionErrorMetres:stat(errors),
    rawPnpPositionErrorMetres:stat(rawError),workerMsDiagnostic:stat(costs),covarianceMsDiagnostic:stat(covCost)};
}
const variants=profile==='geometry'?{baseline:[],bounded:['--yaw-search=bounded'],pixel:['--measurement=pixel'],
  combined:['--yaw-search=bounded','--measurement=pixel']}:{baseline:[],pixel:['--measurement=pixel'],
  mahalanobis:['--measurement=pixel','--association=mahalanobis'],huber:['--measurement=pixel','--robust=huber'],
  mahalanobisHuber:['--measurement=pixel','--association=mahalanobis','--robust=huber']};
const cases=[],logs=[];let parityFrames=0,localAccepted=0,pixelUpdates=0;
const scenarios=[['frontal',0],['frontal',.5],['oblique',.5],['radial',.5],['yaw-jump',.5],...(profile==='robust'?[['corner-outlier',.2],['smooth-motion',.2]]:[])];
for(const [name,noise] of scenarios) {
  const rows=fixture(name,noise),out={};
  for(const [variant,args] of Object.entries(variants))out[variant]=run(worker,args,rows);
  const original=run(production,[],rows);
  for(let i=0;i<rows.length;i++) {
    assert.deepEqual(semantic(out.baseline[i]),semantic(original[i]),'default baseline numerical parity');parityFrames++;
    assert.deepEqual(out.pixel[i].researchObservation.solvedPoses,out.baseline[i].researchObservation.solvedPoses,'R-only candidate does not alter Solver poses');
  }
  const scores=Object.fromEntries(Object.entries(out).map(([v,o])=>[v,summary(rows,o)]));
  const objectiveLoss=[];
  for(let i=0;i<rows.length;i++) {
    const a=residual(rows[i],out.baseline[i].researchObservation.solvedPoses[0]);
    const b=out.bounded?residual(rows[i],out.bounded[i].researchObservation.solvedPoses[0]):null;
    if(a!==null&&b!==null)objectiveLoss.push(b-a);
    logs.push({scene:name,noisePixels:noise,frame:i+1,input:rows[i].packet,scorerOnly:rows[i].scorerOnly,
      outputs:Object.fromEntries(Object.entries(out).map(([v,o])=>[v,o[i]])),independentObjective:{baseline:a,bounded:b,loss:a!==null&&b!==null?b-a:null}});
  }
  assert.equal(scores.pixel.covarianceMissing,0,'R lookup must survive Armor copies');
  localAccepted+=scores.bounded?.localAccepted??0;pixelUpdates+=scores.pixel.accepted;
  cases.push({scene:name,noisePixels:noise,variants:scores,boundedObjectiveLossInternalPixelSum:stat(objectiveLoss)});
}
if(profile==='geometry')assert.ok(localAccepted>0,'bounded path must actually run, not always fall back');
assert.ok(pixelUpdates>0,'pixel-R candidate must actually perform updates');
const sensitivityRows=fixture('oblique',.5),sensitivityOutputs={};
for(const scale of [.5,1,2])sensitivityOutputs[scale]=run(worker,['--measurement=pixel','--jacobian-step-scale='+scale],sensitivityRows);
const stepSensitivity=[];
for(const scale of [.5,2]) {
  const relative=[];
  for(let i=0;i<count;i++) {
    const base=sensitivityOutputs[1][i].researchObservation.usedVariance[0],next=sensitivityOutputs[scale][i].researchObservation.usedVariance[0];
    if(base&&next)for(let k=0;k<4;k++)relative.push(Math.abs(next[k]-base[k])/base[k]);
  }
  stepSensitivity.push({stepScale:scale,relativeVarianceChange:stat(relative)});
}
const sigmaHalf=run(worker,['--measurement=pixel','--pixel-sigma=.25'],sensitivityRows),sigmaRatio=[];
const floor=[.000025,.000025,.000025,.00030461741978670857];
for(let i=0;i<count;i++) {
  const a=sigmaHalf[i].researchObservation.usedVariance[0],b=sensitivityOutputs[1][i].researchObservation.usedVariance[0];
  if(a&&b)for(let k=0;k<4;k++)if(a[k]>floor[k]*1.01)sigmaRatio.push((b[k]-floor[k])/(a[k]-floor[k]));
}
fs.mkdirSync(directory,{recursive:true});
const bytes=gzipSync(logs.map(row=>JSON.stringify(row)).join('\n')+'\n'),dataPath=path.join(directory,'observation-frames.jsonl.gz');fs.writeFileSync(dataPath,bytes);
const report={schema:'whuga-observation-research-v1',date:'2026-12-02',moduleChecksPassed:true,promotion:'not_evaluated',
  profile,
  baselineParityFrames:parityFrames,variants,workerSha256:hash(fs.readFileSync(worker)),productionSha256:hash(fs.readFileSync(production)),
  cases,jacobianStepSensitivity:stepSensitivity,pixelSigmaScalingRatioAfterFloors:stat(sigmaRatio),
  data:{path:dataPath,rows:logs.length,sha256:hash(bytes)},
  limitations:['C4 is a local upright-panel projection approximation to R, not a statistically calibrated covariance of PnP translation plus yaw refinement.',
    'C3 acceptance threshold is an engineering residual gate; the independent residual loss relative to the full baseline search is reported.',
    'Costs are diagnostics under potentially shared CPU load, not speed acceptance. No hit-rate test, RGB detector, F11 or original-entry migration was performed.',
    'All candidate prior pixel sigmas are fixed public settings independent of the fixture noise label. Truth is used only after worker output.',
    'Position error is for the observed fixture board and does not by itself prove prediction, control or hit accuracy.'],sourceSha256:hash(fs.readFileSync(__filename))};
const reportPath=path.join(directory,'observation-report.json');fs.writeFileSync(reportPath,JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify({test:'observation-research',moduleChecksPassed:true,parityFrames,localAccepted,pixelUpdates,
  report:reportPath,objectiveLoss:cases.map(c=>({scene:c.scene,noise:c.noisePixels,...c.boundedObjectiveLossInternalPixelSum})),stepSensitivity,projectiles:0}));
