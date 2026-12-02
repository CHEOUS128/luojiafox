'use strict';
const fs=require('fs'),path=require('path'),assert=require('assert/strict'),{spawnSync}=require('child_process'),{createHash}=require('crypto');
const base=path.resolve(__dirname,'..'),root=path.resolve(base,'..');
const old=process.env.WHUGA_UV_BASELINE_WORKER||path.join(base,'bin-research-uv/whuga-autoaim-game.exe'),exe=process.env.WHUGA_WORKER_EXE||path.join(base,'bin-research-uv-plate-v2/whuga-autoaim-game.exe');
const inputDir=path.join(root,'开发记录/自瞄研究续作_20261202/uv/同输入逐帧');let checks=0;
function check(v,m){assert.ok(v,m);++checks;}
function run(file,args,input){const x=spawnSync(file,args,{input:input.map(x=>JSON.stringify(x)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:48*1024*1024});assert.ifError(x.error);assert.equal(x.status,0,x.stderr);return x.stdout.trim().split(/\r?\n/).map(JSON.parse);}
const clean=o=>{const {processingMs,plateChoiceDiagnostics,...rest}=o;return rest;};const cases=[];
for(const scenario of ['static','radial','lateral','camera-pose','noisy']){
 const input=fs.readFileSync(path.join(inputDir,scenario+'-input.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse),args=['--tracking=baseline','--motion-gate','--uv=pixel','--uv-sigma-pixels=.75'];
 const uv=run(old,args,input),nearest=run(exe,args,input),face=run(exe,[...args,'--plate-choice=face-on'],input),observed=run(exe,[...args,'--plate-choice=observed-visible'],input);
 let facePlans=0,observedPlans=0;
 for(let i=0;i<input.length;i++){
  assert.deepEqual(clean(uv[i]),clean(nearest[i]),'nearest preserves all prior UV numeric outputs');++checks;
  for(const [name,current]of [['face-on',face[i]],['observed-visible',observed[i]]]){
   check(current.status!=='error','legal pixel input accepted');
   for(const key of ['position','velocity','center','armors']){assert.deepEqual(current[key],uv[i][key],'selection does not mutate the live Tracker '+key);++checks;}
   const expected=name==='face-on'?'whuga-game-uv-face-on-research-20261202-v2':'whuga-game-uv-observed-visible-research-20261202-v2';check(current.build===expected,'independent candidate quality context');
   const d=current.plateChoiceDiagnostics;if(!d||!current.valid)continue;
   check(d.sampleBoards.length===100&&d.sampleFacings.length===100,'actual trajectory trace complete');
   check(d.sampleBoards[50]===d.referenceBoard,'centre reference choice matches actual sample');
   check(d.observedBoard===current.selectedArmor,'observed anchor is separately identified');
   if(name==='face-on')facePlans++;else observedPlans++;
  }
 }
 cases.push({scenario,frames:input.length,facePlans,observedPlans});
}
for(const args of [['--plate-choice=face-on'],['--uv=pixel','--plate-choice=oracle']]){const x=spawnSync(exe,args,{input:'',encoding:'utf8',timeout:5000,windowsHide:true});check(x.status!==0,'invalid/unsupported use rejected');}
const sha=f=>createHash('sha256').update(fs.readFileSync(f)).digest('hex');const result={schema:'whuga-UV-three-plate-policy-check-v1',passed:true,checks,uvBaselineSha256:sha(old),candidateSha256:sha(exe),cases,scope:'Same UV estimates, three selection policies only; no shot or detector acceptance. The observed-visible policy explicitly releases its anchor when the predicted model plate faces away.'};
if(process.env.WHUGA_PLATE_REPORT)fs.writeFileSync(process.env.WHUGA_PLATE_REPORT,JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));
