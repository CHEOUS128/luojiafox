'use strict';
const fs=require('fs'),path=require('path'),assert=require('assert/strict'),{spawnSync}=require('child_process'),{createHash}=require('crypto');
const base=path.resolve(__dirname,'..'),root=path.resolve(base,'..');
const old=process.env.WHUGA_UV_BASELINE_WORKER||path.join(base,'bin-research-uv/whuga-autoaim-game.exe'),exe=process.env.WHUGA_WORKER_EXE||path.join(base,'bin-research-uv-imm-v2/whuga-autoaim-game.exe');
const inputDir=path.join(root,'开发记录/自瞄研究续作_20261202/uv/同输入逐帧');let checks=0;
function check(v,m){assert.ok(v,m);++checks;}
function run(file,args,input){const x=spawnSync(file,args,{input:input.map(x=>JSON.stringify(x)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:48*1024*1024});assert.ifError(x.error);assert.equal(x.status,0,x.stderr);return x.stdout.trim().split(/\r?\n/).map(JSON.parse);}
const clean=o=>{const {processingMs,motionDiagnostics,...rest}=o;return rest;};const cases=[];
for(const scenario of ['static','radial','lateral','camera-pose','noisy']){
 const input=fs.readFileSync(path.join(inputDir,scenario+'-input.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse),args=['--tracking=baseline','--motion-gate','--uv=pixel','--uv-sigma-pixels=.75'];
 const uv=run(old,args,input),defaultModel=run(exe,args,input),baseline=run(exe,[...args,'--motion-model=baseline'],input),imm=run(exe,[...args,'--motion-model=imm'],input);
 let updates=0,tracking=0,weightsMin=1,weightsMax=0;
 for(let i=0;i<input.length;i++){
  assert.deepEqual(clean(uv[i]),clean(defaultModel[i]),'IMM disabled preserves old UV numeric output');++checks;
  assert.deepEqual(clean(defaultModel[i]),clean(baseline[i]));++checks;
  check(imm[i].status!=='error','legal pixel input accepted');
  check(imm[i].build==='whuga-game-uv-imm-research-20261202-v2','unique IMM context');
  if(imm[i].motionDiagnostics){const w=imm[i].motionDiagnostics.weights;check(Array.isArray(w)&&w.length===2&&w.every(x=>Number.isFinite(x)&&x>=0)&&Math.abs(w[0]+w[1]-1)<1e-10,'likelihood weights finite and normalized');weightsMin=Math.min(weightsMin,w[1]);weightsMax=Math.max(weightsMax,w[1]);}
  updates+=imm[i].uvDiagnostics?.updates??0;tracking+=imm[i].status==='tracking';
 }
 check(updates>0,'IMM performs pixel corrections');
 cases.push({scenario,frames:input.length,updates,tracking,highQProbabilityMin:weightsMin,highQProbabilityMax:weightsMax});
}
const invalid=spawnSync(exe,['--motion-model=imm'],{input:'',encoding:'utf8',windowsHide:true,timeout:5000});check(invalid.status!==0,'IMM cannot run against legacy PnP update');
const bad=spawnSync(exe,['--uv=pixel','--motion-model=oracle'],{input:'',encoding:'utf8',windowsHide:true,timeout:5000});check(bad.status!==0,'unknown model rejected');
const sha=f=>createHash('sha256').update(fs.readFileSync(f)).digest('hex');const result={schema:'whuga-UV-vs-UV-IMM-check-v1',passed:true,checks,uvBaselineSha256:sha(old),immSha256:sha(exe),cases,meaning:'Two CV models with different public translational Q, genuine interaction/likelihood weights/total covariance; not CA or Singer.',limitations:'Synthetic backend functionality, not projectile hit acceptance. Same fixed pixel R and input data for all branches; no scene label.'};
if(process.env.WHUGA_IMM_REPORT)fs.writeFileSync(process.env.WHUGA_IMM_REPORT,JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));
