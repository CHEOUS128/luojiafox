'use strict';
// Same causal pixels, fixed-R ablation. No shots, online truth or noise labels.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..'),repo=path.resolve(root,'..');
const candidate=process.env.WHUGA_WORKER_EXE||path.join(root,'bin-research-measurement/whuga-autoaim-game.exe');
const baseline=process.env.WHUGA_BASELINE_WORKER||path.join(root,'bin/whuga-autoaim-game.exe');
const inputDir=path.join(repo,'开发记录/自瞄研究_20261202/E1_intercept/同输入逐帧');
const outputDir=process.env.WHUGA_MEASUREMENT_ARTIFACTS;
if(outputDir)fs.mkdirSync(outputDir,{recursive:true});
let checks=0;
function check(v,m){assert.ok(v,m);checks++;}
function run(exe,args,input){const x=spawnSync(exe,args,{input:input.map(f=>JSON.stringify(f)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:64*1024*1024});assert.ifError(x.error);assert.equal(x.status,0,x.stderr);return x.stdout.trim().split(/\r?\n/).map(JSON.parse);}
function clean(x){const {processingMs,measurementDiagnostics,plannerDiagnostics,researchGeometry,...rest}=x;return rest;}
const cases=[],inputs=fs.readdirSync(inputDir).filter(x=>x.endsWith('-input.jsonl'));
for(const name of inputs){const input=fs.readFileSync(path.join(inputDir,name),'utf8').trim().split(/\r?\n/).map(JSON.parse),args=['--tracking=baseline','--motion-gate'];
 const prior=run(baseline,args,input),current=run(candidate,args,input),explicit=run(candidate,[...args,'--measurement=baseline'],input),scaled=run(candidate,[...args,'--measurement=scaled','--measurement-position-sigma=0.05','--measurement-yaw-sigma-deg=5'],input);
 assert.equal(current.length,input.length);let changed=0;
 for(let i=0;i<input.length;i++){
  assert.deepEqual(clean(current[i]),clean(prior[i]),'all old outputs equal in default research build');checks++;
  assert.deepEqual(clean(current[i]),clean(explicit[i]));checks++;
  check(scaled[i].status!=='error','legal observations accepted');
  check(scaled[i].build==='whuga-game-measurement-research-20261202-v1','independent candidate identity');
  check(Math.abs(scaled[i].measurementDiagnostics.positionSigmaMetres-.05)<1e-12,'configured fixed position sigma');
  check(Math.abs(scaled[i].measurementDiagnostics.yawSigmaDegrees-5)<1e-12,'configured fixed yaw sigma');
  if(scaled[i].quality?.workerBuild)check(scaled[i].quality.workerBuild===scaled[i].build,'independent quality context');
  if(JSON.stringify(scaled[i].velocity)!==JSON.stringify(current[i].velocity))changed++;
 }
 cases.push({input:name,frames:input.length,scaledVelocityDifferentFrames:changed});
 if(outputDir){fs.writeFileSync(path.join(outputDir,name.replace('-input','-baseline-output')),current.map(x=>JSON.stringify(x)).join('\n')+'\n');fs.writeFileSync(path.join(outputDir,name.replace('-input','-scaled-output')),scaled.map(x=>JSON.stringify(x)).join('\n')+'\n');}
}
const invalid=[];
for(const value of ['0','-1','nan','inf','1.1','0.1oops',''])invalid.push('--measurement-position-sigma='+value);
for(const value of ['0','-1','nan','inf','46','5deg',''])invalid.push('--measurement-yaw-sigma-deg='+value);
invalid.push('--measurement=oracle');
for(const option of invalid){const x=spawnSync(candidate,['--measurement=scaled',option],{input:'',encoding:'utf8',windowsHide:true,timeout:5000});check(x.status!==0,'reject malformed/out-of-bound config '+option);}
const first=JSON.parse(fs.readFileSync(path.join(inputDir,inputs[0]),'utf8').split(/\r?\n/)[0]);
for(const field of ['observer','ownVelocity','targetPosition','futurePath','trueNoisePixels']){const x=run(candidate,['--measurement=scaled'],[{...first,[field]:[0,0,0]}])[0];check(x.status==='error'&&!x.valid,'reject hidden field '+field);}
const result={schema:'whuga-fixed-measurement-research-check-v1',passed:true,checks,baselineSha256:createHash('sha256').update(fs.readFileSync(baseline)).digest('hex'),candidateSha256:createHash('sha256').update(fs.readFileSync(candidate)).digest('hex'),cases,
 baseline:{positionSigmaMetres:.005,yawSigmaDegrees:1},candidate:{positionSigmaMetres:.05,yawSigmaDegrees:5},limitations:'Fixed-R parameter ablation, not pixel covariance propagation; no hit-rate inference from these interface checks.'};
if(process.env.WHUGA_MEASUREMENT_REPORT)fs.writeFileSync(process.env.WHUGA_MEASUREMENT_REPORT,JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify(result));
