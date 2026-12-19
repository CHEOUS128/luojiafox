'use strict';
// Saved legal observation replay only. No game/score state enters this worker.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const {rpc,sha,root}=require('./aim-research-runtime.cjs');
const {assertObservationContract,semanticOutput}=require('./aim-research-contract.cjs');
const base=path.join(root,'开发记录/自瞄研究续作_20261202');
const output=path.join(base,'uv-joint');fs.mkdirSync(output,{recursive:true});
const executable=path.join(root,'autoaim_bridge/bin-research-uv-joint/whuga-autoaim-game.exe');
const originalUV=path.join(root,'autoaim_bridge/bin-research-uv/whuga-autoaim-game.exe');
const input=path.join(base,'uv/同输入逐帧');
let checks=0;const check=(value,message)=>{checks++;assert.ok(value,message);};
function normalized(value){const clean=semanticOutput(value);delete clean.uvJointDiagnostics;return clean;}
const arms={baseline:['--uv=pixel'],joint:['--uv=pixel','--uv-joint=stacked'],
  schmidt:['--uv=pixel','--uv-geometry=schmidt'],both:['--uv=pixel','--uv-joint=stacked','--uv-geometry=schmidt']};
(async()=>{
  const rows=[];
  for(const name of ['static','radial','lateral','camera-pose','noisy']){
    const frames=fs.readFileSync(path.join(input,name+'-input.jsonl'),'utf8').trim().split('\n').map(JSON.parse);
    const reference=rpc(originalUV,['--uv=pixel']);
    const workers=Object.fromEntries(Object.entries(arms).map(([a,args])=>[a,rpc(executable,args)]));
    const logs=Object.fromEntries(Object.keys(arms).map(a=>[a,[]]));
    const counts=Object.fromEntries(Object.keys(arms).map(a=>[a,{frames:0,valid:0,updates:0,schmidt:0,joint:0,maximumBoards:0}]));
    try{
      for(const frame of frames){
        assertObservationContract(frame);const previous=await reference.ask(frame);
        for(const [arm,worker] of Object.entries(workers)){
          const result=await worker.ask(frame);logs[arm].push(result);const count=counts[arm];count.frames++;
          check(result.status!=='error',name+' '+arm+' error');check(result.seq===frame.seq&&result.time===frame.time,'frame identity');
          const j=result.uvJointDiagnostics,u=result.uvDiagnostics;check(j&&u,'diagnostics present');
          check(!(u.pnpCalls>0&&u.updates>0),'initialization cannot reuse pixels');
          if(result.valid)count.valid++;
          count.updates+=u.updates;count.schmidt+=j.schmidtUpdates;count.joint+=j.jointUpdates;
          count.maximumBoards=Math.max(count.maximumBoards,j.usedBoards);
          check(j.uniquePixels<=16&&j.dimensions===j.uniquePixels*2,'bounded unique dimensions');
          check(j.jointUpdates<=1&&u.updates<=1,'only one correction per frame');
          if(arm==='baseline'){assert.deepEqual(normalized(result),normalized(previous));checks++;}
          if(j.schmidtUpdates)check(j.assignedBoards===1&&j.independentGeometryRank<3,'weak single board only');
          if(arm==='joint'||arm==='both')check(j.joint===true,'joint flag');
          if(arm==='baseline'||arm==='schmidt')check(j.joint===false,'joint ablation');
        }
      }
    }finally{await reference.close();for(const w of Object.values(workers))await w.close();}
    for(const [arm,log]of Object.entries(logs))fs.writeFileSync(path.join(output,name+'-'+arm+'.jsonl'),log.map(JSON.stringify).join('\n')+'\n');
    rows.push({scenario:name,inputFrames:frames.length,inputSha256:sha(path.join(input,name+'-input.jsonl')),arms:counts});
  }
  // A saved closed-loop input stream contains actual two-plate visibility.
  // Replay does not inherit its scorer or target state; it is zero new shots.
  const multiSource=path.join(base,'uv-measured-screen/self-lateral-5m-402001-uv/frames.jsonl');
  const multiFrames=fs.readFileSync(multiSource,'utf8').trim().split('\n').map(JSON.parse).filter(row=>row.packet).slice(0,120).map(row=>row.packet);
  const multiWorkers={joint:rpc(executable,arms.joint),reverse:rpc(executable,arms.joint),duplicate:rpc(executable,arms.joint)};
  const multiLogs={joint:[],reverse:[],duplicate:[]};let multiUpdates=0,maximumBoards=0,duplicateFrames=0;
  function estimate(value){const result=normalized(value);delete result.uvDiagnostics;delete result.observationCount;return result;}
  try{
    for(const frame of multiFrames){
      assertObservationContract(frame);
      const reversed=structuredClone(frame);reversed.armors.reverse();
      const duplicated=structuredClone(frame);if(!frame.reset&&frame.armors.length){duplicated.armors.push(structuredClone(frame.armors[0]));duplicateFrames++;}
      const a=await multiWorkers.joint.ask(frame),b=await multiWorkers.reverse.ask(reversed),c=await multiWorkers.duplicate.ask(duplicated);
      multiLogs.joint.push(a);multiLogs.reverse.push(b);multiLogs.duplicate.push(c);
      assert.deepEqual(estimate(a),estimate(b));checks++;
      assert.deepEqual(estimate(a),estimate(c));checks++;
      check(a.uvJointDiagnostics.dimensions===a.uvJointDiagnostics.uniquePixels*2,'stack dimension count');
      maximumBoards=Math.max(maximumBoards,a.uvJointDiagnostics.usedBoards);
      if(a.uvJointDiagnostics.usedBoards>1)multiUpdates++;
    }
  }finally{for(const worker of Object.values(multiWorkers))await worker.close();}
  check(multiUpdates>0&&maximumBoards===2,'actual two-board correction exercised');
  fs.writeFileSync(path.join(output,'multi-input.jsonl'),multiFrames.map(JSON.stringify).join('\n')+'\n');
  for(const [arm,logs]of Object.entries(multiLogs))fs.writeFileSync(path.join(output,'multi-'+arm+'.jsonl'),logs.map(JSON.stringify).join('\n')+'\n');
  const invalid=[['--uv-joint=stacked'],['--uv-geometry=schmidt'],['--uv=pixel','--uv-shared-pose-deg=NaN','--uv-joint=stacked'],
    ['--uv=pixel','--uv-shared-focal-relative=-1','--uv-joint=stacked'],['--uv=pixel','--uv-shared-principal-pixels=1'],
    ['--uv=pixel','--uv-joint=stacked','--uv-shared-pose-deg=1oops']];
  for(const args of invalid){const test=spawnSync(executable,args,{input:'',encoding:'utf8',windowsHide:true});check(test.status!==0,'invalid flag refused');}
  const sources=['game_uv_joint.hpp','game_uv_joint_target.inc','game_uv_research.cmake','game_tracking.cmake','game_innovation.cmake','worker.cpp','CMakeLists.txt','build-research-uv-joint.cmd','tests/uv_joint_model_test.cpp'];
  const report={schema:'whuga-uv-joint-replay-v1',passed:true,checks,projectileEmissions:0,baseline:'original UV pixel branch',
    originalUVSha256:sha(originalUV),candidateSha256:sha(executable),cases:rows,invalidCliRefusals:invalid.length,
    multiBoardReplay:{source:path.relative(root,multiSource),sourceSha256:sha(multiSource),frames:multiFrames.length,
      multiBoardUpdates:multiUpdates,maximumBoards,duplicateFrames,orderingInvariant:true,duplicateEstimateInvariant:true},
    sources:sources.map(name=>({path:'autoaim_bridge/'+name,sha256:sha(path.join(root,'autoaim_bridge',name))})),
    limitations:['Same-input synthetic legal-corner replay; no detector, no shot count, no performance conclusion.',
      'Multi-board numerical/association/duplicate/clutter controls are in the independent C++ model test.',
      'Single-vehicle model cannot establish true identity when different same-class vehicles project near-identical observations.',
      'D3/C6 remain candidates; all four arms require separate closed-loop hit validation.']};
  fs.writeFileSync(path.join(output,'同输入验证.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
})().catch(e=>{console.error(e.stack);process.exitCode=1;});
