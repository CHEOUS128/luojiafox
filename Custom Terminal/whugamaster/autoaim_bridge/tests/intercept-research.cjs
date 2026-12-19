'use strict';
// Identical causal pixels for every worker. World fixtures project the image;
// no world/own velocity, board identity, or future state enters worker IO.
const assert=require('node:assert/strict'),path=require('node:path'),fs=require('node:fs'),{createHash}=require('node:crypto');
const {spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'..');
const baseline=process.env.WHUGA_BASELINE_WORKER||path.join(root,'bin/whuga-autoaim-game.exe');
const candidate=process.env.WHUGA_WORKER_EXE||path.join(root,'bin-research-intercept-next/whuga-autoaim-game.exe');
const camera={width:960,height:540,fx:600,fy:600,cx:480,cy:270};
const artifactDirectory=process.env.WHUGA_INTERCEPT_ARTIFACTS?path.resolve(process.env.WHUGA_INTERCEPT_ARTIFACTS):null;
if(artifactDirectory)fs.mkdirSync(artifactDirectory,{recursive:true});
const sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const artifacts=[];
function archive(name,values){if(!artifactDirectory)return;const file=path.join(artifactDirectory,name);fs.writeFileSync(file,values.map(x=>JSON.stringify(x)).join('\n')+'\n');artifacts.push({file:name,rows:values.length,sha256:sha(file)});}
let checks=0;
function check(value,message){assert.ok(value,message);checks++;}
function frames(radial,lateral=0){return Array.from({length:120},(_,i)=>{
  const t=(i+1)*.02,width=.247,height=.1736;
  const xyz=[8+radial*t,0,lateral*t];
  const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>[
    camera.cx+camera.fx*(xyz[2]+r*width/2)/xyz[0],camera.cy-camera.fy*(xyz[1]+u*height/2)/xyz[0]]);
  return {schema:'whuga-observation-v1',session:'abcdef0123456789abcdef0123456789',seq:i+1,time:t,reset:i===0,
    camera,yaw:0,pitch:0,armors:[{points,width,height,color:'red',number:3,type:'small'}],
    prediction:{speed:22,gravity:9.7833,delaySeconds:0}};
});}
function run(exe,args,values){
  const result=spawnSync(exe,args,{input:values.map(x=>JSON.stringify(x)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:32*1024*1024});
  assert.ifError(result.error);assert.equal(result.status,0,result.stderr);
  const rows=result.stdout.trim().split(/\r?\n/).map(JSON.parse);assert.equal(rows.length,values.length);return rows;
}
function clean(row){const {processingMs,plannerDiagnostics,...rest}=row;return rest;}
const rows=[];
for(const [radial,lateral] of [[0,0],[-1,0],[1,0],[0,.5],[-1,.5]]){
  const input=frames(radial,lateral),args=['--tracking=baseline','--motion-gate'];
  const prior=run(baseline,args,input),defaultResearch=run(candidate,args,input),explicitResearch=run(candidate,[...args,'--intercept=baseline'],input);
  for(let i=0;i<input.length;i++){
    assert.deepEqual(clean(prior[i]),clean(defaultResearch[i]),'research default retains all production numerical output');checks++;
    assert.deepEqual(clean(defaultResearch[i]),clean(explicitResearch[i]));checks++;
  }
  const iterative=run(candidate,[...args,'--intercept=iterative'],input);
  const caseName=`radial-${radial}-lateral-${lateral}`;
  archive(caseName+'-input.jsonl',input);archive(caseName+'-production.jsonl',prior);
  archive(caseName+'-research-default.jsonl',defaultResearch);archive(caseName+'-research-explicit-baseline.jsonl',explicitResearch);
  archive(caseName+'-iterative.jsonl',iterative);
  let maxResidual=0,failures=0,converged=0;
  for(let i=0;i<input.length;i++){
    const current=iterative[i],diag=current.plannerDiagnostics;
    check(current.status!=='error','legal image input accepted');
    if(!diag)continue;
    check(diag.interceptIterations<=5,'strict evaluation budget');
    if(current.valid){
      check(current.build==='whuga-game-intercept-research-20261202-v1','candidate has independent runtime build identity');
      check(current.quality.workerBuild===current.build,'quality context cannot silently reuse baseline build identity');
      check(diag.interceptConverged&&diag.interceptResidualSeconds<=1e-4,'only publish converged time');
      check(diag.referenceSampleBoards.length===100,'actual reference selection recorded for every trajectory sample');
      check(diag.referenceSampleBoards[50]===diag.referenceEstimatedBoard,'centre diagnostic uses actual Planner sample');
      check(diag.identitySource.includes('not Tracker::last_id'),'estimated identity semantics explicit');
      maxResidual=Math.max(maxResidual,diag.interceptResidualSeconds);converged++;
    } else {check(!diag.interceptConverged,'nonconverged intercept invalidates candidate output');failures++;}
    assert.deepEqual(current.position,defaultResearch[i].position);checks++;
    assert.deepEqual(current.velocity,defaultResearch[i].velocity);checks++;
  }
  check(converged>100,'normal radial model remains solvable');
  rows.push({radial,lateral,frames:input.length,converged,failures,maxResidualSeconds:maxResidual,
    finalBaselineResidualSeconds:defaultResearch.at(-1).plannerDiagnostics.referenceFlightResidualSeconds,
    finalCandidateResidualSeconds:iterative.at(-1).plannerDiagnostics.referenceFlightResidualSeconds});
}
for(const field of ['observer','ownVelocity','targetPosition','futurePath']){
  const value={...frames(0)[0],[field]:[0,0,0]};
  const rejected=run(candidate,['--intercept=iterative'],[value])[0];
  check(rejected.status==='error'&&!rejected.valid,'iterative candidate rejects hidden field '+field);
}
const result={schema:'whuga-intercept-research-check-v1',passed:true,checks,baseline,candidate,baselineSha256:sha(baseline),candidateSha256:sha(candidate),cases:rows,artifacts,
  limitations:'Identical synthetic image observations only; not projectile hit-rate or real-time end-to-end proof. Per-sample selection remains baseline; fixed board only within intercept solve.'};
if(process.env.WHUGA_INTERCEPT_REPORT)fs.writeFileSync(process.env.WHUGA_INTERCEPT_REPORT,JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify(result));
