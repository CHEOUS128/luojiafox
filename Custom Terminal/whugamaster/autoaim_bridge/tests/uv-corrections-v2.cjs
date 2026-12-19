'use strict';
// Functionality only: reuse legal image packets; never send scorer records.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const base=path.resolve(__dirname,'..'),root=path.resolve(base,'..');
const uv=path.join(base,'bin-research-uv/whuga-autoaim-game.exe');
const plateOld=path.join(base,'bin-research-uv-plate/whuga-autoaim-game.exe');
const plate=process.env.WHUGA_PLATE_WORKER||path.join(base,'bin-research-uv-plate-v2/whuga-autoaim-game.exe');
const imm=process.env.WHUGA_IMM_WORKER||path.join(base,'bin-research-uv-imm-v3/whuga-autoaim-game.exe');
const reportDir=process.env.WHUGA_CORRECTIONS_REPORT_DIR||path.join(root,'开发记录/自瞄研究续作_20261202/uv-corrections-v2');
fs.mkdirSync(reportDir,{recursive:true});
process.on('uncaughtException',error=>{
 fs.writeFileSync(path.join(reportDir,'失败记录-'+Date.now()+'.json'),JSON.stringify({schema:'whuga-uv-corrections-v2-failure',passed:false,message:error.message,stack:error.stack},null,2)+'\n');
 console.error(error.stack);process.exitCode=1;
});
const args=['--tracking=baseline','--motion-gate','--uv=pixel','--uv-sigma-pixels=.75'];
let checks=0;const check=(v,m)=>{assert.ok(v,m);++checks;};
const sha=f=>createHash('sha256').update(fs.readFileSync(f)).digest('hex');
function run(exe,options,input){
 const r=spawnSync(exe,options,{input:input.map(JSON.stringify).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:90000,maxBuffer:160*1024*1024});
 assert.ifError(r.error);assert.equal(r.status,0,r.stderr);
 const output=r.stdout.trim().split(/\r?\n/).map(JSON.parse);
 assert.equal(output.length,input.length);checks++;return output;
}
const strip=(o,fields)=>Object.fromEntries(Object.entries(o).filter(([k])=>!fields.includes(k)));
const clean=o=>strip(o,['processingMs','plateChoiceDiagnostics','motionDiagnostics']);
const fixture=path.join(root,'开发记录/自瞄研究续作_20261202/uv/同输入逐帧/static-input.jsonl');
const staticInput=fs.readFileSync(fixture,'utf8').trim().split(/\r?\n/).map(JSON.parse);
const roleCases=[];
for(const role of [1,7,8,9]){
 const input=staticInput.map(p=>({...p,armors:p.armors.map(a=>({...a,number:role,type:role===1?'big':'small'}))}));
 const baseline=run(uv,args,input),a=run(plate,args,input),b=run(imm,args,input);
 for(let i=0;i<input.length;i++){
  assert.deepEqual(clean(a[i]),clean(baseline[i]),'E2 nearest baseline parity for public role '+role);checks++;
  assert.deepEqual(clean(b[i]),clean(baseline[i]),'IMM disabled baseline parity for public role '+role);checks++;
  check(a[i].status!=='error'&&b[i].status!=='error','legal role accepted');
 }
 roleCases.push({role,frames:input.length,baselineParity:true});
}
// Replay a known weak-observation sequence. These are existing capture packets,
// not new projectile emissions or counterfactual hit-rate measurements.
const history=path.join(root,'开发记录/自瞄研究续作_20261202/uv-fixed-screen/self-fore-aft-5m-403003-uv/frames.jsonl');
const input=fs.readFileSync(history,'utf8').trim().split(/\r?\n/).map(JSON.parse).filter(r=>r.kind==='request').map(r=>r.packet);
const policies=[];
for(const policy of ['nearest','face-on','observed-visible']){
 const options=[...args,'--plate-choice='+policy],old=run(plateOld,options,input),now=run(plate,options,input);
 let validQuality=0,changedBoard=0,maxYawError=0,maxPitchError=0;
 for(let i=0;i<input.length;i++){
  if(policy==='nearest'){
   assert.deepEqual(clean(now[i]),clean(old[i]),'nearest full legacy output parity');checks++;
  }else{
   assert.deepEqual(strip(now[i],['processingMs','build','quality']),strip(old[i],['processingMs','build','quality']),'E2 v2 changes quality only, controls identical');checks++;
  }
  const q=now[i].quality;if(!q?.valid)continue;
  validQuality++;check(q.selectedFutureArmor===now[i].plateChoiceDiagnostics.referenceBoard,'quality board equals actual Planner centre sample at same time');
  const p=q.predictedImpactPosition;check(p.length===3&&p.every(Number.isFinite),'quality point finite');
  assert.deepEqual(p,q.estimatedFutureArmorsAuto[q.selectedFutureArmor]);checks++;
  const d=Math.hypot(p[0],p[1]),g=9.7833,v=22;
  const A=g*d*d/(2*v*v),delta=d*d-4*A*(A+p[2]);
  check(delta>=0,'selected estimated point has a valid game trajectory');
  const pitch=Math.atan((d-Math.sqrt(delta))/(2*A)),yaw=-Math.atan2(p[1],p[0]);
  const ye=Math.abs(Math.atan2(Math.sin(yaw-now[i].predictedTargetYaw),Math.cos(yaw-now[i].predictedTargetYaw)));
  const pe=Math.abs(pitch-now[i].predictedTargetPitch);
  maxYawError=Math.max(maxYawError,ye);maxPitchError=Math.max(maxPitchError,pe);
  check(ye<1e-7&&pe<1e-7,'quality point reconstructs actual Planner yaw AND pitch, not only board ID');
  check(Math.abs(q.futureSeconds-(input[i].prediction.delaySeconds+now[i].flightTime))<1e-10,'future time counted once');
  if(old[i].quality?.valid&&old[i].quality.selectedFutureArmor!==q.selectedFutureArmor)changedBoard++;
 }
 check(validQuality>0,'sequence exercises valid quality for '+policy);
 if(policy!=='nearest')check(changedBoard>0,'sequence exposes the old nearest-only quality bug for '+policy);
 policies.push({policy,frames:input.length,validQuality,changedBoard,maxYawError,maxPitchError,controlParity:true});
}
// A rotating three-board public outpost exercises the actual Target predictor.
// The generator is a sensor fixture; only corners and existing public metadata
// enter the worker, never angular speed or hidden plate identity.
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
function outpost(sign){
 return Array.from({length:180},(_,i)=>{
  const t=(i+1)/60,armors=[];
  for(let id=0;id<3;id++){
   const a=sign*2.8*t+id*2*Math.PI/3,co=Math.cos(a),si=Math.sin(a),x=5-.2765*co,y=-.2765*si;
   if(co*x+si*y<=0)continue;
   const width=.247,height=.1736;
   const points=[[1,1],[-1,1],[-1,-1],[1,-1]].map(([s,u])=>{
    const px=x-si*s*width/2,py=y+co*s*width/2,pz=u*height/2;
    return [camera.cx-camera.fx*py/px,camera.cy-camera.fy*pz/px];
   });
   armors.push({points,color:'red',number:8,type:'small',width,height});
  }
  return {schema:'whuga-observation-v1',session:'1234567890abcdef1234567890abcdef',seq:i+1,time:t,reset:i===0,camera,yaw:0,pitch:0,armors,prediction:{speed:22,gravity:9.7833,delaySeconds:.02}};
 });
}
const outposts=[];
for(const sign of [1,-1]){
 const packets=outpost(sign),results=run(imm,[...args,'--motion-model=imm'],packets);
 check(results.every(r=>r.status!=='error'),'rotating public outpost input accepted');
 const constrained=Math.max(0,...results.map(r=>r.motionDiagnostics?.turnRateConstraints??0));
 check(constrained>0,'live role8 bank receives original converged public turn-rate constraint');
 outposts.push({direction:sign,frames:packets.length,constraints:constrained,trackingFrames:results.filter(r=>r.status==='tracking').length});
 fs.writeFileSync(path.join(reportDir,'outpost-'+sign+'-input.jsonl'),packets.map(JSON.stringify).join('\n')+'\n');
 fs.writeFileSync(path.join(reportDir,'outpost-'+sign+'-output.jsonl'),results.map(JSON.stringify).join('\n')+'\n');
}
const result={schema:'whuga-uv-plate-v2-imm-v3-corrections-check',passed:true,checks,sha256:{uv:sha(uv),plateOld:sha(plateOld),plateV2:sha(plate),immV3:sha(imm)},roleCases,policies,outposts,
 scope:'Functionality and exact default/control parity only; zero new projectile emissions. Historical image replay is not new hit-rate evidence.'};
fs.writeFileSync(path.join(reportDir,'功能与同刻质量验证.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify(result));

