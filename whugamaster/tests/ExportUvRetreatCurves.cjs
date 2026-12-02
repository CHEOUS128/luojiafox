'use strict';
// Read-only post-processing of two archived seed403003 runs. No child process,
// compiler, worker, game process or projectile is started by this script.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..');
const option=(name,fallback)=>process.argv.find(s=>s.startsWith('--'+name+'='))?.slice(name.length+3)??fallback;
const campaign=path.resolve(option('campaign',path.join(root,'开发记录/自瞄研究续作_20261202/uv-fixed-screen')));
const out=path.resolve(option('output',path.join(root,'开发记录/自瞄研究续作_20261202/uv/退回时序导出')));
const read=file=>JSON.parse(fs.readFileSync(file,'utf8').replace(/^\uFEFF/,''));
const lines=file=>fs.readFileSync(file,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const wrap=a=>Math.atan2(Math.sin(a),Math.cos(a));
const finite=x=>typeof x==='number'&&Number.isFinite(x);
const xyDistance=(a,b)=>Math.hypot(a[0]-b[0],a[1]-b[1]);
const panelSourceHash='b934058c13e07fbecddc77c59683f105f03229607fbd137c922d8136e79b7d06';
// Original Archived ArcadeBody front formula, not the current run's estimated
// radius. This is scorer geometry only. Fail rather than silently use a changed
// catalog or generalize this role3/front/stationary case to other conditions.
function frontPoint(truth){
 const {target}=truth;
 assert.equal(target.role,3);assert.ok(finite(target.scale)&&finite(target.height));
 const radius=(.35+.012+.022+.0009)*target.scale;
 const height=Math.max(.485*target.height,.11*.93*target.scale+.009*target.scale);
 return [target.position[0]+radius*Math.cos(target.yaw),target.position[1]+height,target.position[2]+radius*Math.sin(target.yaw)];
}
// Same-time ideal direction with emission-inherited velocity. Future own
// acceleration/displacement never enters; target is stationary in these logs.
function idealStaticPanel(point,observer,speed=22,gravity=9.7833,lifetime=3){
 const v=observer.velocity,origin=observer.position;
 const displacement=t=>[point[0]-origin[0]-v[0]*t,point[1]-origin[1]-v[1]*t+.5*gravity*t*t,point[2]-origin[2]-v[2]*t];
 const f=t=>Math.hypot(...displacement(t))-speed*t;
 let lo=0,hi=null,previous=f(0);
 for(let i=1;i<=3000;++i){
  const t=i*lifetime/3000,value=f(t);
  if(previous>0&&value<=0){hi=t;lo=(i-1)*lifetime/3000;break;}
  previous=value;
 }
 if(hi===null)return null;
 for(let i=0;i<64;++i){const mid=(lo+hi)/2;if(f(mid)>0)lo=mid;else hi=mid;}
 const time=(lo+hi)/2,d=displacement(time);
 return {time,yaw:Math.atan2(d[2],d[0]),pitch:Math.atan2(d[1],Math.hypot(d[0],d[2]))};
}
function stats(values){const a=values.filter(finite).sort((a,b)=>a-b);return {n:a.length,p50:a[Math.floor(a.length*.5)]??null,p95:a[Math.floor(a.length*.95)]??null,max:a.at(-1)??null};}
fs.mkdirSync(out,{recursive:true});
const all=[],runs=[];
for(const suffix of ['baseline','uv']){
 const run='self-fore-aft-5m-403003-'+suffix,folder=path.join(campaign,run),report=read(path.join(folder,'report.json'));
 assert.equal(report.config.seed,403003);assert.equal(report.config.role,3);assert.equal(report.config.motion,'stationary');assert.equal(report.config.shooterMotion,'fore-aft');
 assert.equal(report.sourceHashes['src/ArcadeBody.cs'],panelSourceHash,'Historical scorer geometry must match archived Catalog');
 const truthFile=path.join(folder,'scorer-truth.jsonl'),frameFile=path.join(folder,'frames.jsonl');
 const truth=lines(truthFile),byTick=new Map(truth.map(t=>[t.tick,t]));
 assert.equal(byTick.size,truth.length,'No duplicate truth ticks');
 const frames=lines(frameFile).filter(f=>f.kind==='result');
 const rows=[];let missingPlanning=0,missingIdeal=0;
 for(const frame of frames){
  const r=frame.response;if(!finite(r?.planningTime)){missingPlanning++;continue;}
  const time=r.planningTime,tick=Math.round(time*60);assert.ok(Math.abs(time*60-tick)<1e-7,'Exact 60 Hz planning time expected');
  const t=byTick.get(tick);assert.ok(t,'No truth at actual planning tick '+tick);
  const p=frontPoint(t),ideal=idealStaticPanel(p,t.observer,report.publicSimulationProfile.roles['3'].speedMetresPerSecond,report.publicSimulationProfile.gravity,report.publicSimulationProfile.lifetimeSeconds);
  if(!ideal)missingIdeal++;
  const haveRadius=Array.isArray(r.center)&&Array.isArray(r.armors)&&r.armors.length>=2;
  const referenceErrorRad=ideal&&finite(r.predictedTargetYaw)&&finite(r.predictedTargetPitch)?Math.hypot(wrap(r.predictedTargetYaw-ideal.yaw),r.predictedTargetPitch-ideal.pitch):null;
  // The archived worker exported ABS(w), not signed w. Keep missing data blank.
  const estimatedTurnRateRadS=finite(r.quality?.features?.[7])?r.quality.features[7]:null;
  const row={run,time,estimatedTurnRateRadS,radius1M:haveRadius?xyDistance(r.armors[0],r.center):null,radius2M:haveRadius?xyDistance(r.armors[1],r.center):null,referenceErrorRad};
  rows.push(row);all.push(row);
 }
 runs.push({run,workerSha256:report.workerSha256,archivedShots:report.actualEmitted,archivedHits:report.hits,rows:rows.length,missingPlanning,missingIdeal,
  sourceHashes:{report:sha(path.join(folder,'report.json')),frames:sha(frameFile),truth:sha(truthFile)},
  radius1M:stats(rows.map(r=>r.radius1M)),radius2M:stats(rows.map(r=>r.radius2M)),turnRateAbsRadS:stats(rows.map(r=>r.estimatedTurnRateRadS)),referenceErrorRad:stats(rows.map(r=>r.referenceErrorRad))});
}
const columns=['run','time','estimatedTurnRateRadS','radius1M','radius2M','referenceErrorRad'];
const cell=v=>v===null||v===undefined?'':typeof v==='string'?'"'+v.replace(/"/g,'""')+'"':String(v);
const csv=[columns.join(','),...all.map(r=>columns.map(c=>cell(r[c])).join(','))].join('\n')+'\n';
fs.writeFileSync(path.join(out,'uv-retreat-curves.csv'),csv);
const metadata={schema:'whuga-archived-UV-retreat-curves-v1',newProjectileEmissions:0,sourceCampaign:campaign,runs,columns,
 turnRateMeaning:'estimatedTurnRateRadS stores ABS(w), because archived quality.features[7] is turnRateAbs. Missing quality stays blank; do not draw an invented signed estimate.',
 timeMeaning:'actual response.planningTime; truth joined at the exact same 60Hz tick, not capture time or response apply time',
 referenceErrorMeaning:'hypot(wrap(predictedTargetYaw-idealYaw),predictedTargetPitch-idealPitch), same small-angle 2-axis norm used in the prior report; not a new hit probability',
 scorerBoundary:'front geometry and planning-time observer pose/velocity are scorer-only; no recorded truth goes to an algorithm; no future own acceleration or future position is used',
 geometryMeaning:'Archived role3 front damageable panel under Catalog SHA '+panelSourceHash,
 experimentCounting:'Only two existing fixed-screen seed403003 runs; 100 historical shots each. This export does not replay a controller and is not a new closed-loop comparison.'};
fs.writeFileSync(path.join(out,'uv-retreat-curves-metadata.json'),JSON.stringify(metadata,null,2)+'\n');
console.log(JSON.stringify({csv:path.join(out,'uv-retreat-curves.csv'),rows:all.length,newProjectileEmissions:0,runs}));

