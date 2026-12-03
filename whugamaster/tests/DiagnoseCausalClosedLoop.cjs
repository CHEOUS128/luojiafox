'use strict';
// Offline scorer-side analysis only: recorded requests/results/truth/shots.
// No worker RPC, game process, controls sent to a host, or new projectile.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),crypto=require('node:crypto');
const root=path.resolve(__dirname,'..'),base=path.join(root,'开发记录/自瞄总评_20261202'),out=path.join(base,'audit/closed-loop-diagnosis');
const campaigns=process.argv.slice(2);assert.ok(campaigns.length);fs.mkdirSync(out,{recursive:true});
const geometry=JSON.parse(fs.readFileSync(path.join(base,'audit/uniform-geometry/result.json'))),sha=f=>crypto.createHash('sha256').update(fs.readFileSync(f)).digest('hex');
const lines=f=>fs.readFileSync(f,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const wrap=x=>Math.atan2(Math.sin(x),Math.cos(x)),norm=x=>Math.hypot(...x),sub=(a,b)=>a.map((x,i)=>x-b[i]),deg=180/Math.PI;
function stats(v){v=v.filter(Number.isFinite).sort((a,b)=>a-b);const at=p=>v[Math.min(v.length-1,Math.floor(v.length*p))]??null;return{n:v.length,mean:v.length?v.reduce((a,b)=>a+b,0)/v.length:null,p50:at(.5),p95:at(.95),max:v.at(-1)??null};}
function trueBoards(truth,shape){return shape.map((p,i)=>{const a=truth.target.yaw+i*Math.PI/2;const point=[truth.target.position[0]+p.radius*Math.cos(a),truth.target.position[1]+p.centerHeight,truth.target.position[2]+p.radius*Math.sin(a)];const rel=sub(point,truth.observer.position);return{pointAuto:[rel[0],-rel[2],rel[1]],normalYaw:wrap(Math.PI-a),visible:Math.cos(a)*(truth.observer.position[0]-point[0])+Math.sin(a)*(truth.observer.position[2]-point[2])>0};});}
function goal(control,now){
 if(!control.active||!control._target)return null;
 const t=control._target,elapsed=Math.max(0,now-t.receivedAt)/1000,age=t.age,rate=control._coast?{yaw:0,pitch:0}:t.rate;
 let angles={yaw:t.yaw+rate.yaw*(control._coast?0:Math.min(.12,elapsed+(t.originalInputs?age:0))),pitch:t.pitch+rate.pitch*(control._coast?0:Math.min(.12,elapsed+(t.originalInputs?age:0)))};
 const at=elapsed+age;
 if(t.sequence&&!control._coast&&at<=.4){const i=Math.min(39,Math.floor(at/.01)),u=Math.max(0,Math.min(1,(at-i*.01)/.01));
  for(const [axis,k]of [['yaw',0],['pitch',1]]){const a=t.sequence[i][k],b=t.sequence[i+1][k],v0=t.sequence[i][k+2],v1=t.sequence[i+1][k+2],d=axis==='yaw'?wrap(b-a):b-a;
   angles[axis]=a+(-2*u*u*u+3*u*u)*d+(u*u*u-2*u*u+u)*.01*v0+(u*u*u-u*u)*.01*v1+(axis==='pitch'?control.options.pitchOffset:0);}}
 return angles;
}
const runDetails=[],sourceIndex=[],timeRows=[],viewRows=[];
const plotScenes=['static-5m','target-reversal-5m','self-fore-aft-5m'];
for(const name of campaigns){
 const dir=path.join(base,name);assert.ok(fs.existsSync(path.join(dir,'summary.json')),'Only completed campaigns');
 const manifest=JSON.parse(fs.readFileSync(path.join(dir,'manifest.json'))),runs=JSON.parse(fs.readFileSync(path.join(dir,'runs.json')));
 const protocol=JSON.parse(fs.readFileSync(path.join(dir,'protocol.json')));
 sourceIndex.push({campaign:name,protocolSha256:sha(path.join(dir,'protocol.json')),runsSha256:sha(path.join(dir,'runs.json')),protocol});
 for(const row of runs){
  const reportFile=path.join(dir,row.report),rdir=path.dirname(reportFile),report=JSON.parse(fs.readFileSync(reportFile));
  assert.equal(report.config.geometryMode,'public-uniform','This scorer is explicitly restricted to uniform-world campaigns');
  assert.equal(report.sourceHashes['@fixture-body'],geometry.sourceSha256,'Shared exact generated collision/catalog geometry');
  const frames=lines(path.join(rdir,'frames.jsonl')),truth=lines(path.join(rdir,'scorer-truth.jsonl')),shots=lines(path.join(rdir,'shots.jsonl'));
  const requests=frames.filter(f=>f.kind==='request'),results=frames.filter(f=>f.kind==='result'),byTick=new Map(truth.map(s=>[s.tick,s]));
  const trueMaxTurnAbs=Math.max(0,...truth.slice(1).map((s,i)=>Math.abs(wrap(s.target.yaw-truth[i].target.yaw))/((s.tick-truth[i].tick)/60))),falseSpinApplicable=trueMaxTurnAbs<1e-8;
  const shape=geometry.rows.find(x=>x.role===report.config.role&&!x.low).shape,statuses={},lossEvidence={},values={centerHorizontal:[],centerVertical:[],solvedPosition:[],solvedRange:[],solvedNormalDeg:[],quarterPhaseErrorDeg:[],radius:[],turnAbs:[],sampledStepDeg:[],sampledSpeedDegSec:[],sampledAccelerationDegSec2:[],executionGoalErrorDeg:[],referenceMpcGapDeg:[],activeSegmentSeconds:[]};
  let radiusSamples=0,radiusBoundary=0,falseSpin=0,turnSamples=0,previousStatus=null,lostTransitions=0,eligibleFrames=0,acceptedUpdates=0,noMatchFrames=0;
  for(const frame of results){const o=frame.response,s=byTick.get(frame.captureTick);statuses[o.status]=(statuses[o.status]??0)+1;
   if(previousStatus!=='lost'&&o.status==='lost'){lostTransitions++;const reason=!o.observationCount?'no_observed_panels':o.researchObservation?.accepted>0?'lost_after_accepted_update_health_or_divergence_not_separated':o.researchObservation?.noMatch>0?'no_match_reported':'unreported_internal_cause';lossEvidence[reason]=(lossEvidence[reason]??0)+1;}previousStatus=o.status;
   if(o.researchObservation?.accepted>0)acceptedUpdates++;if(o.researchObservation?.noMatch>0)noMatchFrames++;
   if(!s)continue;const actual=trueBoards(s,shape),visible=actual.filter(p=>p.visible);
   for(const pose of o.researchObservation?.solvedPoses??[]){if(!visible.length)continue;const matched=visible.reduce((a,b)=>norm(sub(pose.slice(0,3),a.pointAuto))<norm(sub(pose.slice(0,3),b.pointAuto))?a:b);
    values.solvedPosition.push(norm(sub(pose.slice(0,3),matched.pointAuto)));values.solvedRange.push(Math.abs(norm(pose.slice(0,3))-norm(matched.pointAuto)));values.solvedNormalDeg.push(Math.abs(wrap(pose[3]-matched.normalYaw))*deg);}
   let horizontal=null,phase=null,radii=[],turn=null;
   if(o.controlEligible){eligibleFrames++;
    if(o.center&&o.armors?.length===4){const c=[s.target.position[0]-s.observer.position[0],-(s.target.position[2]-s.observer.position[2])];horizontal=Math.hypot(o.center[0]-c[0],o.center[1]-c[1]);values.centerHorizontal.push(horizontal);
     // State z is an armor mounting plane; compare to actual plate height minus eye, never chassis ground origin.
     values.centerVertical.push(Math.min(...shape.map(p=>Math.abs(o.center[2]-(s.target.position[1]+p.centerHeight-s.observer.position[1])))));
     radii=o.armors.map(p=>Math.hypot(p[0]-o.center[0],p[1]-o.center[1]));for(const radius of radii){values.radius.push(radius);radiusSamples++;if(Math.abs(radius-.12)<.00001||Math.abs(radius-.4)<.00001)radiusBoundary++;}
     const angle=Math.atan2(o.center[1]-o.armors[0][1],o.center[0]-o.armors[0][0]);phase=Math.min(...actual.map(p=>Math.abs(wrap(angle-p.normalYaw))))*deg;values.quarterPhaseErrorDeg.push(phase);
    }
    turn=o.quality?.features?.[7]??null;if(Number.isFinite(turn)){values.turnAbs.push(turn);turnSamples++;if(falseSpinApplicable&&turn>.5)falseSpin++;}
    if(Number.isFinite(o.predictedTargetYaw)&&Number.isFinite(o.yaw))values.referenceMpcGapDeg.push(Math.hypot(wrap(o.predictedTargetYaw-o.yaw),o.predictedTargetPitch-o.pitch)*deg);
   }
   if(plotScenes.includes(row.scene)&&row.seed%1000===1)timeRows.push({campaign:name,scene:row.scene,seed:row.seed,variant:row.variant,captureTime:frame.captureTime,applyTime:frame.applyTick/60,status:o.status,eligible:!!o.controlEligible,centerHorizontalError:horizontal,radiusMin:radii.length?Math.min(...radii):null,radiusMax:radii.length?Math.max(...radii):null,phaseQuarterErrorDeg:phase,estimatedTurnAbs:turn});
  }
  if(plotScenes.includes(row.scene)&&row.seed%1000===1)for(const f of requests)viewRows.push({campaign:name,scene:row.scene,seed:row.seed,variant:row.variant,time:f.packet.time,yawDeg:f.packet.yaw*deg,pitchDeg:f.packet.pitch*deg});
  let prev=null,prevSpeed=null;for(const f of requests){if(prev){const dt=f.packet.time-prev.packet.time;if(dt>0){const delta=Math.hypot(wrap(f.packet.yaw-prev.packet.yaw),f.packet.pitch-prev.packet.pitch)*deg,v={yaw:wrap(f.packet.yaw-prev.packet.yaw)*deg/dt,pitch:(f.packet.pitch-prev.packet.pitch)*deg/dt,mid:(f.packet.time+prev.packet.time)/2};values.sampledStepDeg.push(delta);values.sampledSpeedDegSec.push(Math.hypot(v.yaw,v.pitch));if(prevSpeed&&v.mid>prevSpeed.mid)values.sampledAccelerationDegSec2.push(Math.hypot(v.yaw-prevSpeed.yaw,v.pitch-prevSpeed.pitch)/(v.mid-prevSpeed.mid));prevSpeed=v;}}prev=f;}
  // Replay only recorded algorithm responses through the recorded controller.
  // Truth is not passed to either accept or step; match every recorded shot axis.
  const pinned=manifest.variants.find(v=>v.name===row.variant),Controller=require(pinned.controllerFile),controller=new Controller(report.config.controllerOptions),at=new Map();
  for(const f of results){const a=at.get(f.applyTick)??[];a.push(f);at.set(f.applyTick,a);}
  const shotAt=new Map(shots.map(s=>[Math.round(s.shotTime*60),s]));let view={yaw:report.config.initialYaw,pitch:report.config.initialPitch},segmentStart=null,maxReplayError=0,activeShots=0,activeHits=0;
  for(let tick=0;tick<=truth.at(-1).tick;tick++){
   for(const f of at.get(tick)??[]){if(report.config.controlEnabled)controller.accept(f.response,tick/60*1000,{ageMs:f.ageMs});else controller.reset('evaluation-control-disabled');}
   if(controller.active&&segmentStart===null)segmentStart=tick/60;else if(!controller.active&&segmentStart!==null){values.activeSegmentSeconds.push(tick/60-segmentStart);segmentStart=null;}
   const shot=shotAt.get(tick);if(shot){const error=Math.hypot(wrap(view.yaw-shot.yaw),view.pitch-shot.pitch);maxReplayError=Math.max(maxReplayError,error);assert.ok(error<1e-9,'Recorded controller replays exact shot axis');
    const g=goal(controller,tick/60*1000);if(g){values.executionGoalErrorDeg.push(Math.hypot(wrap(g.yaw-shot.yaw),g.pitch-shot.pitch)*deg);activeShots++;activeHits+=+shot.hit;}}
   view=controller.step(view,1/60,(tick+1)/60*1000);
  }
  if(segmentStart!==null)values.activeSegmentSeconds.push(truth.at(-1).tick/60-segmentStart);
  runDetails.push({campaign:name,scene:row.scene,variant:row.variant,seed:row.seed,shots:shots.length,hits:shots.filter(s=>s.hit).length,activeShots,activeHits,eligibleFrames,results:results.length,statuses,lostTransitions,lossEvidence,acceptedUpdates,noMatchFrames,radiusSamples,radiusBoundary,turnSamples,falseSpin,trueMaxTurnAbs,falseSpinApplicable,controllerReplayMaxRadians:maxReplayError,sourceHashes:Object.fromEntries(['report.json','frames.jsonl','scorer-truth.jsonl','shots.jsonl'].map(n=>[n,sha(path.join(rdir,n))])),metrics:Object.fromEntries(Object.entries(values).map(([k,v])=>[k,stats(v)])),rawValues:values});
 }
}
const keys=[...new Set(runDetails.map(r=>[r.campaign,r.scene,r.variant].join('/')))];
const grouped=keys.map(key=>{const rows=runDetails.filter(r=>[r.campaign,r.scene,r.variant].join('/')===key),sum=k=>rows.reduce((s,r)=>s+r[k],0),lossEvidence={};for(const row of rows)for(const[k,v]of Object.entries(row.lossEvidence))lossEvidence[k]=(lossEvidence[k]??0)+v;return{campaign:rows[0].campaign,scene:rows[0].scene,variant:rows[0].variant,runs:rows.length,shots:sum('shots'),hits:sum('hits'),activeShots:sum('activeShots'),activeHits:sum('activeHits'),eligibleRatio:sum('eligibleFrames')/sum('results'),lostTransitions:sum('lostTransitions'),lossEvidence,acceptedUpdates:sum('acceptedUpdates'),noMatchFrames:sum('noMatchFrames'),radiusBoundFraction:sum('radiusSamples')?sum('radiusBoundary')/sum('radiusSamples'):null,falseSpinFraction:rows.every(r=>r.falseSpinApplicable)&&sum('turnSamples')?sum('falseSpin')/sum('turnSamples'):null,metrics:Object.fromEntries(Object.keys(rows[0].rawValues).map(k=>[k,stats(rows.flatMap(r=>r.rawValues[k]))]))};});
const result={schema:'offline-closed-loop-diagnosis-v1',newProjectileEmissions:0,sourceIndex,grouped,runs:runDetails.map(({rawValues,...r})=>r),
 conditions:['All truth use is confined to offline scoring; request/result/control are recorded inputs.','Current estimated center z compares armor mounting plane minus capture eye height, never vehicle ground origin.','Solved-pose error uses nearest visible true plate in 3D; optimistic correspondence, not online identity or proof of uniquely correct association.','Phase compares modulo four equally spaced plates; absolute plate identity remains ambiguous.','Normal/yaw ambiguity, filter motion, association and future selection remain coupled; no unique causal percentage attribution.','Controller replay matches emitted axes; actual-to-held-goal difference is execution error, not an alternative hit probability.','View speed and acceleration are finite differences of recorded camera observations (normally 15Hz), not complete 120Hz control jerk.','Aggregated frames are descriptive dependent samples; no new inference intervals or independent-shot counts.']};
fs.writeFileSync(path.join(out,'diagnosis.json'),JSON.stringify(result,null,2)+'\n');
fs.writeFileSync(path.join(out,'time-series.json'),JSON.stringify(timeRows)+'\n');
fs.writeFileSync(path.join(out,'view-series.json'),JSON.stringify(viewRows)+'\n');
const csv=['campaign,scene,variant,shots,hits,activeShots,activeHits,eligibleRatio,lostTransitions,centerHorizontalP50,centerHorizontalP95,solvedNormalP50,solvedNormalP95,radiusBoundFraction,falseSpinFraction,executionGoalP50,executionGoalP95,viewSpeedP95,viewAccelerationP95,activeSegmentP50',...grouped.map(r=>[r.campaign,r.scene,r.variant,r.shots,r.hits,r.activeShots,r.activeHits,r.eligibleRatio,r.lostTransitions,r.metrics.centerHorizontal.p50,r.metrics.centerHorizontal.p95,r.metrics.solvedNormalDeg.p50,r.metrics.solvedNormalDeg.p95,r.radiusBoundFraction,r.falseSpinFraction,r.metrics.executionGoalErrorDeg.p50,r.metrics.executionGoalErrorDeg.p95,r.metrics.sampledSpeedDegSec.p95,r.metrics.sampledAccelerationDegSec2.p95,r.metrics.activeSegmentSeconds.p50].join(','))].join('\n')+'\n';fs.writeFileSync(path.join(out,'summary.csv'),csv);
console.log(JSON.stringify({runs:runDetails.length,groups:grouped.length,newProjectileEmissions:0,out}));
