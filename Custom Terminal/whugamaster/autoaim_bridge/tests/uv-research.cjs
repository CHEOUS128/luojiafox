'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const base=path.resolve(__dirname,'..'),exe=process.env.WHUGA_WORKER_EXE||path.join(base,'bin-research-uv/whuga-autoaim-game.exe'),production=process.env.WHUGA_BASELINE_WORKER||path.join(base,'bin/whuga-autoaim-game.exe');
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
let checks=0;const check=(v,m)=>{assert.ok(v,m);++checks;};
function frame(seq,{x=5,z=0,yaw=0,pitch=0,noise=0,missing=false,reset=false}={}){
 const width=.247,height=.1736,t=seq/30;
 const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u],i)=>{
  const dx=x,dy=u*height/2,dz=z+r*width/2,cy=Math.cos(yaw),sy=Math.sin(yaw),cp=Math.cos(pitch),sp=Math.sin(pitch);
  const f=dx*cy+dz*sy,dep=f*cp+dy*sp;
  return [camera.cx+camera.fx*(dz*cy-dx*sy)/dep+noise*Math.sin(seq*1.7+i*2.3),camera.cy-camera.fy*(dy*cp-f*sp)/dep+noise*Math.cos(seq*1.3+i*1.8)];
 });
 return {schema:'whuga-observation-v1',session:'1234567890abcdef1234567890abcdef',seq,time:t,reset:seq===1||reset,camera,yaw,pitch,
  armors:missing?[]:[{points,color:'red',number:3,type:'small',width,height}],prediction:{speed:22,gravity:9.7833,delaySeconds:0}};
}
function run(file,args,input){const p=spawnSync(file,args,{input:input.map(x=>JSON.stringify(x)).join('\n')+'\n',encoding:'utf8',timeout:60000,maxBuffer:48*1024*1024,windowsHide:true});assert.ifError(p.error);assert.equal(p.status,0,p.stderr);return p.stdout.trim().split(/\r?\n/).map(JSON.parse);}
const clean=o=>{const {processingMs,uvDiagnostics,...rest}=o;return rest;};
const artifact=process.env.WHUGA_UV_ARTIFACTS;if(artifact)fs.mkdirSync(artifact,{recursive:true});
const cases=[];
for(const scenario of ['static','radial','lateral','camera-pose','noisy']){
 const input=Array.from({length:90},(_,i)=>{const seq=i+1,t=seq/30;return frame(seq,{x:scenario==='radial'?5+.3*t:5,z:scenario==='lateral'?.2*t:0,
  yaw:scenario==='camera-pose'?.12:0,pitch:scenario==='camera-pose'?.06:0,noise:scenario==='noisy'?.3:0});});
 const args=['--tracking=baseline','--motion-gate'],a=run(production,args,input),b=run(exe,args,input),explicit=run(exe,[...args,'--uv=baseline'],input),pixel=run(exe,[...args,'--uv=pixel','--uv-sigma-pixels=.75'],input);
 let updates=0,pnp=0,tracking=0,matched=0,failures=0;
 for(let i=0;i<input.length;i++){
  assert.deepEqual(clean(a[i]),clean(b[i]),'UV default preserves all existing numeric fields');++checks;
  assert.deepEqual(clean(b[i]),clean(explicit[i]));++checks;
  check(pixel[i].status!=='error','legal pixel observations accepted');
  check(pixel[i].build==='whuga-game-uv-research-20261202-v1','independent build');
  const d=pixel[i].uvDiagnostics;
  check(d&&d.sigmaPixels===.75,'original pixel noise configuration');
  check(!(d.pnpCalls>0&&d.updates>0),'same frame never PnP-initialized and UV-updated');
  updates+=d.updates;pnp+=d.pnpCalls;tracking+=pixel[i].status==='tracking';matched+=!!pixel[i].matchedThisFrame;failures+=!pixel[i].valid;
  if(pixel[i].quality?.workerBuild)check(pixel[i].quality.workerBuild===pixel[i].build,'quality calibration context isolated');
 }
 check(updates>0,'non-placeholder pixel correction was executed');
 if(scenario==='static'||scenario==='camera-pose'){check(tracking>75,'stable legal view reaches and retains tracking');check(pnp===1,'static sequence initializes once, no per-frame PnP');}
 cases.push({scenario,frames:input.length,updates,pnpSolverCalls:pnp,tracking,matched,invalid:failures});
 if(artifact){for(const [name,data] of [['input',input],['production',a],['research-baseline',b],['pixel',pixel]])fs.writeFileSync(path.join(artifact,scenario+'-'+name+'.jsonl'),data.map(x=>JSON.stringify(x)).join('\n')+'\n');}
}
const lifecycle=Array.from({length:90},(_,i)=>frame(i+1,{missing:i>=25&&i<45,reset:i===75})),lost=run(exe,['--uv=pixel'],lifecycle);
check(lost.slice(27,45).some(o=>o.status==='lost'),'missing observations expire the track');
check(lost[45].uvDiagnostics.pnpCalls===1&&lost[45].uvDiagnostics.updates===0,'reacquisition uses PnP only');
check(lost[75].uvDiagnostics.pnpCalls===1&&lost[75].uvDiagnostics.updates===0,'explicit pose reset initializes without double-use');
for(let i=25;i<45;i++)check(lost[i].uvDiagnostics.updates===0&&lost[i].uvDiagnostics.pnpCalls===0,'no corners never fabricate updates');
for(const key of ['observer','ownVelocity','targetPosition','futurePath','trueNoisePixels'])check(run(exe,['--uv=pixel'],[{...frame(1),[key]:[0,0,0]}])[0].status==='error','reject hidden field '+key);
for(const value of ['0','-1','nan','inf','11','0.75px','']){const result=spawnSync(exe,['--uv=pixel','--uv-sigma-pixels='+value],{input:'',encoding:'utf8',timeout:5000,windowsHide:true});check(result.status!==0,'invalid pixel sigma rejected');}
const sha=f=>createHash('sha256').update(fs.readFileSync(f)).digest('hex');
const result={schema:'whuga-four-corner-uv-check-v1',passed:true,checks,productionSha256:sha(production),candidateSha256:sha(exe),cases,
 limitations:['Synthetic four-corner backend checks only, no detector or projectile experiment.','Fixed public per-pixel R and one matched board per frame; not multi-board fusion or learned covariance.','Same original 11-state prediction and Planner; auxiliary single-board KF is not updated by the pixel branch.']};
if(process.env.WHUGA_UV_REPORT)fs.writeFileSync(process.env.WHUGA_UV_REPORT,JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));
