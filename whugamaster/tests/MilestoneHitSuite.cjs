'use strict';
// Frozen original-input, paired controller acceptance. Scenario truth stays in
// the driver/scorer, never the worker packet or online quality feature vector.
const fs=require('node:fs'),path=require('node:path'),{spawn,spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const root=path.resolve(__dirname,'..'),out=path.resolve(option('output','milestone-hit-suite'));
const worker=path.resolve(option('worker',path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
const shots=Number(option('shots','100')),runs=Number(option('runs','10')),concurrency=Number(option('jobs','3'));
const split=option('split','test'),seed=Number(option('seed','62001'));
const inheritMotion=process.argv.includes('--inherit-motion'),candidateBlend=option('candidate-blend',null);
const selectedVariant=option('variant','both');
if(!['both','baseline','candidate'].includes(selectedVariant))throw Error('variant must be both, baseline or candidate');
const variantNames=selectedVariant==='both'?['baseline','candidate']:[selectedVariant];
const inputs={baseline:path.resolve(option('baseline-controller',path.join(__dirname,'fixtures/aim-control-v5a.cjs'))),candidate:path.resolve(option('candidate-controller',path.join(root,'web/aim-control.js')))};
const scenes=[
  ['static-3m','stationary','stationary',3],['static-5m','stationary','stationary',5],['static-8m','stationary','stationary',8],
  ['target-reversal-5m','fullspeed-reversal','stationary',5],['target-reversal-8m','fullspeed-reversal','stationary',8],
  ['target-spin-5m','spin','stationary',5],['self-lateral-5m','stationary','lateral',5],
  ['self-fore-aft-5m','stationary','fore-aft',5],['self-diagonal-5m','stationary','diagonal',5],
  ['both-moving-5m','fullspeed-reversal','lateral',5]
];
fs.mkdirSync(out,{recursive:true});fs.mkdirSync(path.join(out,'frozen'),{recursive:true});
const sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const frozenFiles=[worker,__filename,path.join(__dirname,'HitRateBenchmark.cjs'),path.join(__dirname,'HitBenchmarkProcess.cs'),path.join(__dirname,'hit-benchmark-clock.cjs'),path.join(root,'web/aim-quality.js'),path.join(root,'src/Game.cs'),path.join(root,'src/SeasonRules.cs'),path.join(root,'src/GameShotTelemetry.cs'),path.join(root,'src/GameSimulation.cs'),path.join(root,'simulation-profile.json')];
const beforeHashes=frozenFiles.map(file=>{
  const relative=path.relative(root,file),snapshot=path.join('frozen','source',relative.startsWith('..')?path.basename(file):relative),destination=path.join(out,snapshot);
  fs.mkdirSync(path.dirname(destination),{recursive:true});fs.copyFileSync(file,destination);
  return {file,sha256:sha(file),snapshot};
});
const controllers={};
for(const name of variantNames){const file=inputs[name];controllers[name]=path.join(out,'frozen','aim-control-'+name+'.cjs');fs.copyFileSync(file,controllers[name]);}
const jobs=[];for(let i=0;i<scenes.length;i++)for(const variant of variantNames)jobs.push({variant,index:i,id:scenes[i][0],motion:scenes[i][1],shooterMotion:scenes[i][2],distance:scenes[i][3],seed:seed+i*1000});
let cursor=0;
async function execute(job){
  const stem=path.join(out,job.variant+'-'+job.id),fd=fs.openSync(stem+'.log','w');
  try{
    const args=[path.join(__dirname,'HitRateBenchmark.cjs'),'--worker='+worker,'--input-contract=original','--tracking=baseline','--motion-gate',
      '--controller-file='+controllers[job.variant],'--motion='+job.motion,'--shooter-motion='+job.shooterMotion,
      '--role=3','--distance='+job.distance,'--seed='+job.seed,'--shots='+shots,'--runs='+runs,'--split='+split,
      '--run-id='+job.id,'--directory='+stem,'--report='+stem+'.json','--jsonl='+stem+'.jsonl'];
    if(inheritMotion)args.push('--inherit-motion');
    if(job.variant==='candidate'&&candidateBlend!==null)args.push('--observed-rate-blend='+candidateBlend);
    const child=spawn(process.execPath,args,{windowsHide:true,stdio:['ignore',fd,fd]});
    const code=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',resolve);});
    if(code!==0)throw Error(job.variant+'/'+job.id+' failed; '+stem+'.log');
    job.report=stem+'.json';job.jsonl=stem+'.jsonl';const report=JSON.parse(fs.readFileSync(job.report,'utf8'));
    job.shots=report.totalShots??report.actualEmitted;job.hits=report.hits??report.layers.actual.hits;
    console.log(JSON.stringify({completed:job.variant+'/'+job.id,shots:job.shots,hits:job.hits}));
  }finally{fs.closeSync(fd);}
}
async function queue(){while(cursor<jobs.length)await execute(jobs[cursor++]);}
const csv=(rows,columns)=>columns.join(',')+'\n'+rows.map(r=>columns.map(key=>JSON.stringify(r[key]??'')).join(',')).join('\n')+'\n';
async function main(){
  await Promise.all(Array.from({length:concurrency},queue));
  for(const entry of beforeHashes)if(sha(entry.file)!==entry.sha256)throw Error('Source changed while collecting frozen evidence: '+entry.file);
  const variants={};
  for(const variant of variantNames){
    const text=jobs.filter(j=>j.variant===variant).map(j=>fs.readFileSync(j.jsonl,'utf8')).join('');
    const rows=text.trim().split(/\r?\n/).map(JSON.parse),jsonl=path.join(out,variant+'.jsonl');fs.writeFileSync(jsonl,text);
    const compact=rows.map(r=>({variant,scene:r.scene,shooterMotion:r.shooterMotion,distance:r.distance,targetRole:r.targetRole,seed:r.seed,runId:r.runId,shotId:r.shotId,shotTime:r.shotTime,
      hit:+r.hit,reason:r.reason,panel:r.panel,inputContract:r.inputContract,inheritMotion:r.inheritMotion,projectileRule:r.projectileRule,delayTicks:r.delayTicks,observationTicks:r.observationTicks,
      yaw:r.yaw,pitch:r.pitch,observationTime:r.observation?.time,tracking:r.output?.status,qualityValid:r.quality?.valid,
      probability:r.quality?.probability,qualityReason:r.quality?.reason,...Object.fromEntries((r.quality?.featureNames||[]).map((name,i)=>[name,r.quality.features?.[i]]))}));
    const columns=[...new Set(compact.flatMap(r=>Object.keys(r)))];fs.writeFileSync(path.join(out,variant+'-shots.csv'),csv(compact,columns));
    variants[variant]={shots:rows.length,hits:rows.filter(r=>r.hit).length,hitRate:rows.filter(r=>r.hit).length/rows.length,jsonl,jsonlSha256:sha(jsonl),csv:path.join(out,variant+'-shots.csv'),controller:controllers[variant],controllerSha256:sha(controllers[variant])};
  }
  let comparison=null,groups=[];
  if(selectedVariant==='both'){
    const comparisonFile=path.join(out,'comparison.json');
    const compare=spawnSync(process.execPath,[path.join(__dirname,'CompareHitReports.cjs'),variants.baseline.jsonl,variants.candidate.jsonl,comparisonFile],{encoding:'utf8',windowsHide:true,maxBuffer:8*1024*1024});
    if(compare.status!==0)throw Error(compare.stderr+compare.stdout);
    comparison=JSON.parse(fs.readFileSync(comparisonFile,'utf8'));
    groups=comparison.conditions.map(c=>({targetMotion:c.condition[0],shooterMotion:c.condition[1],distance:c.condition[2],targetRole:c.condition[3],delayTicks:c.condition[4],runs:c.runs,
      shotsPerVersion:c.shots,baselineHits:c.beforeHits,candidateHits:c.afterHits,baselineRate:c.beforeRate,candidateRate:c.afterRate,difference:c.difference,differenceLow95:c.bootstrap95[0],differenceHigh95:c.bootstrap95[1]}));
  }else{
    groups=jobs.map(j=>({targetMotion:j.motion,shooterMotion:j.shooterMotion,distance:j.distance,targetRole:3,delayTicks:0,runs,
      shotsPerVersion:j.shots,baselineHits:j.variant==='baseline'?j.hits:null,candidateHits:j.variant==='candidate'?j.hits:null,
      baselineRate:j.variant==='baseline'?j.hits/j.shots:null,candidateRate:j.variant==='candidate'?j.hits/j.shots:null,
      difference:null,differenceLow95:null,differenceHigh95:null}));
  }
  fs.writeFileSync(path.join(out,'comparison-groups.csv'),csv(groups,Object.keys(groups[0])));
  const summary={schema:'whuga-milestone-original-input-acceptance-v1',inputContract:'competition-observation-v1',variant:selectedVariant,inheritMotion,projectileRule:inheritMotion?'muzzle-relative-with-motion':'world-fixed-no-motion',candidateBlend,createdAt:new Date().toISOString(),
    variants,comparison,conditions:groups,sourceFiles:beforeHashes,jobs,
    accounting:'Each variant separately emits the stated real Game projectiles. Calibration/train/validation rows are not counted here; diagnostic shadows are excluded.',
    limits:'Scripted driver calls production MoveVehicles with camera-independent movement heading only during movement. Same emission axis, source Game projectiles and collisions. Analytic corners, no GPU/network; no engine positions/velocities in worker packets.'};
  fs.writeFileSync(path.join(out,'summary.json'),JSON.stringify(summary,null,2)+'\n');
  console.log(JSON.stringify({summary:path.join(out,'summary.json'),variants,difference:comparison?.difference??null}));
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
