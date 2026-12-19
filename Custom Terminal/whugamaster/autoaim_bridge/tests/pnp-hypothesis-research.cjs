'use strict';
// L1 same-corner test. Fixture truth is only read after the subprocess returns.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {spawnSync}=require('node:child_process'),{createHash}=require('node:crypto'),{gzipSync}=require('node:zlib');
const {canonicalObservation,semanticOutput}=require('../../tests/aim-research-contract.cjs');
const root=path.resolve(__dirname,'../..');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const worker=path.resolve(option('worker',path.join(root,'autoaim_bridge/bin-research-pnp-hypothesis/whuga-autoaim-game.exe')));
const production=path.resolve(option('production',path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
const directory=path.resolve(option('directory',path.join(root,'开发记录/自瞄研究续作_20261202/geometry/pnp-hypothesis')));
const frames=Number(option('frames','80'));
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
const hash=bytes=>createHash('sha256').update(bytes).digest('hex');
const wrap=a=>Math.atan2(Math.sin(a),Math.cos(a));
let seed;
function random(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return(seed+.5)/4294967296;}
function gaussian(){return Math.sqrt(-2*Math.log(random()))*Math.cos(2*Math.PI*random());}
function fixture(name,distance,noise) {
  seed=20261202;const rows=[];
  for(let i=0;i<frames;i++) {
    const x=name==='radial'?distance-2*i/(frames-1):distance,z=name==='oblique'?.2:0;
    const angle=name==='oblique'?.8:name==='near-frontal'?.12*Math.sin(i*.08):name==='yaw-jump'?(i<frames/2?.2:1.):0;
    const width=.24,height=.16;
    const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
      const px=x-r*width*Math.sin(angle)/2,pz=z+r*width*Math.cos(angle)/2;
      return [camera.cx+camera.fx*pz/px+noise*gaussian(),camera.cy-camera.fy*u*height/(2*px)+noise*gaussian()];
    });
    rows.push({packet:canonicalObservation({schema:'whuga-observation-v1',session:'1234567890abcdef1234567890abcdef',
      seq:i+1,time:(i+1)*.04,reset:i===0,camera,yaw:0,pitch:0,armors:[{points,color:'blue',number:3,type:'small',width,height}],
      prediction:{speed:22,gravity:9.7833,delaySeconds:0}}),scorerOnly:{observedPanel:[x,-z,0],yaw:-angle}});
  }
  return rows;
}
function run(exe,args,rows) {
  const p=spawnSync(exe,['--tracking=baseline','--motion-gate',...args],{
    input:rows.map(r=>JSON.stringify(r.packet)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:60000,maxBuffer:128*1024*1024});
  assert.ifError(p.error);assert.equal(p.status,0,p.stderr);
  const out=p.stdout.trim().split(/\r?\n/).map(JSON.parse);assert.equal(out.length,rows.length);return out;
}
function semantic(o){const copy=semanticOutput(o);delete copy.researchObservation;delete copy.pnpHypothesisDiagnostics;return copy;}
function stats(values){const v=values.filter(Number.isFinite).sort((a,b)=>a-b);return {count:v.length,mean:v.length?v.reduce((s,x)=>s+x,0)/v.length:null,p95:v[Math.floor((v.length-1)*.95)]??null,max:v.at(-1)??null};}
function summary(rows,outputs) {
  const rawPosition=[],rawYaw=[],refinedPosition=[],refinedYaw=[],rawYawJumps=[],refinedYawJumps=[],cost=[];
  let errors=0,tracked=0,fallbacks=0,twoSolutions=0,ambiguous=0,history=0,changed=0,lastRaw,lastRefined;
  for(let i=0;i<outputs.length;i++) {
    const output=outputs[i],truth=rows[i].scorerOnly;
    errors+=+(output.status==='error');tracked+=+(output.status==='tracking');cost.push(output.processingMs);
    const refined=output.researchObservation?.solvedPoses?.[0];
    const baselineRaw=output.pnpHypothesisDiagnostics?.baselineRawPoses?.[0];
    if(baselineRaw) {
      rawPosition.push(Math.hypot(...baselineRaw.slice(0,3).map((x,k)=>x-truth.observedPanel[k])));
      rawYaw.push(Math.abs(wrap(baselineRaw[3]-truth.yaw)));
      if(lastRaw!==undefined)rawYawJumps.push(Math.abs(wrap(baselineRaw[3]-lastRaw)));lastRaw=baselineRaw[3];
    }
    if(refined) {
      refinedPosition.push(Math.hypot(...refined.slice(0,3).map((x,k)=>x-truth.observedPanel[k])));
      refinedYaw.push(Math.abs(wrap(refined[3]-truth.yaw)));
      if(lastRefined!==undefined)refinedYawJumps.push(Math.abs(wrap(refined[3]-lastRefined)));lastRefined=refined[3];
    }
    for(const record of output.pnpHypothesisDiagnostics?.sets??[]) {
      const valid=record.candidates.filter(c=>c.finite&&c.positiveDepth&&Number.isFinite(c.normalizedPixelCost)&&c.normalizedPixelCost>=0);
      twoSolutions+=+(valid.length===2);ambiguous+=+record.ambiguous;history+=+record.historyUsed;
      changed+=+(record.selected>=0&&record.selected!==record.minReprojection);fallbacks+=+record.baselineFallback;
      if(record.selected>=0) {
        const selected=record.candidates[record.selected];
        assert.ok(selected.finite&&selected.positiveDepth,'selected hypothesis must have all corners in front');
        assert.ok(selected.normalizedPixelCost<=Math.min(...valid.map(x=>x.normalizedPixelCost))+4+1e-10,'history cannot select outside declared pixel-cost margin');
        if(!record.historyUsed)assert.equal(record.selected,record.minReprojection,'without useful ambiguous history, use reprojection minimum');
        rawPosition.push(Math.hypot(...selected.pose.slice(0,3).map((x,k)=>x-truth.observedPanel[k])));
        rawYaw.push(Math.abs(wrap(selected.pose[3]-truth.yaw)));
        if(lastRaw!==undefined)rawYawJumps.push(Math.abs(wrap(selected.pose[3]-lastRaw)));lastRaw=selected.pose[3];
      } else if(record.baselineFallback&&record.fallbackValid) {
        const pose=record.fallbackPose;
        rawPosition.push(Math.hypot(...pose.slice(0,3).map((x,k)=>x-truth.observedPanel[k])));
        rawYaw.push(Math.abs(wrap(pose[3]-truth.yaw)));
        if(lastRaw!==undefined)rawYawJumps.push(Math.abs(wrap(pose[3]-lastRaw)));lastRaw=pose[3];
      }
    }
  }
  return {frames:outputs.length,errorFrames:errors,trackedFrames:tracked,twoSolutions,ambiguousFrames:ambiguous,historyRanked:history,
    differentFromMinReprojection:changed,baselineFallbacks:fallbacks,
    selectedRawPositionErrorMetres:stats(rawPosition),selectedRawYawErrorRadians:stats(rawYaw),
    refinedPositionErrorMetres:stats(refinedPosition),refinedYawErrorRadians:stats(refinedYaw),
    selectedRawYawJumpRadians:stats(rawYawJumps),refinedYawJumpRadians:stats(refinedYawJumps),workerMsDiagnostic:stats(cost)};
}
const conditions=[['frontal',3,0],['frontal',5,.5],['frontal',8,1],['oblique',5,.5],['near-frontal',5,.5],['near-frontal',8,.5],['radial',8,.5],['yaw-jump',5,.5]];
const logs=[],cases=[];let parityFrames=0,historyFrames=0,changedFrames=0;
for(const [scene,distance,noise] of conditions) {
  const rows=fixture(scene,distance,noise),baseline=run(worker,[],rows),candidate=run(worker,['--pnp-choice=history'],rows),original=run(production,[],rows);
  for(let i=0;i<rows.length;i++) {
    assert.deepEqual(semantic(baseline[i]),semantic(original[i]),'default candidate remains production baseline');parityFrames++;
    if(candidate[i].status!=='error')assert.match(candidate[i].build,/pnp-hypotheses/);
    logs.push({scene,distance,noisePixels:noise,frame:i+1,input:rows[i].packet,scorerOnly:rows[i].scorerOnly,baseline:baseline[i],candidate:candidate[i]});
  }
  const score=summary(rows,candidate);historyFrames+=score.historyRanked;changedFrames+=score.differentFromMinReprojection;
  cases.push({scene,distance,noisePixels:noise,baseline:summary(rows,baseline),candidate:score});
}
assert.ok(historyFrames>0,'history ranking must actually run');
// An explicit new session starts without any prior pose. Fixture oracle is
// deliberately changed without modifying packets in this negative control.
const resetRows=fixture('near-frontal',5,.5),reset=structuredClone(resetRows[0]);
reset.packet.session='abcdef1234567890abcdef1234567890';reset.packet.time=.01;reset.packet.reset=true;
const resetOutput=run(worker,['--pnp-choice=history'],[...resetRows,reset]).at(-1);
assert.ok((resetOutput.pnpHypothesisDiagnostics?.sets??[]).every(s=>!s.historyUsed),'new session cannot inherit old pose ranking');
const poisoned=resetRows.map(row=>({packet:row.packet,scorerOnly:{observedPanel:[-999,999,999],yaw:Math.PI,future:'unrelated'}}));
const a=run(worker,['--pnp-choice=history'],resetRows),b=run(worker,['--pnp-choice=history'],poisoned);
for(let i=0;i<a.length;i++) {
  assert.deepEqual(semantic(a[i]),semantic(b[i]),'scorer truth cannot affect estimates');
  assert.deepEqual(a[i].pnpHypothesisDiagnostics,b[i].pnpHypothesisDiagnostics,'scorer truth cannot affect hypothesis ranking');
}
fs.mkdirSync(directory,{recursive:true});
const data=gzipSync(logs.map(r=>JSON.stringify(r)).join('\n')+'\n'),dataPath=path.join(directory,'pnp-hypothesis-frames.jsonl.gz');fs.writeFileSync(dataPath,data);
const report={schema:'whuga-pnp-hypothesis-research-v1',date:'2026-12-02',moduleChecksPassed:true,promotion:'not_evaluated',
  baselineParityFrames:parityFrames,historyRankedFrames:historyFrames,differentFromMinReprojectionFrames:changedFrames,
  workerSha256:hash(fs.readFileSync(worker)),productionSha256:hash(fs.readFileSync(production)),
  cases,data:{path:dataPath,rows:logs.length,sha256:hash(data)},
  limitations:['Generic planar IPPE returns actual pose hypotheses; all-corner positive depth and reprojection are checked. IPPE_SQUARE is not used.',
    'History only ranks near-tied normalized pixel-cost candidates using past legal observed poses. Its scales and cost margin are engineering priors, not calibrated probabilities.',
    'The existing yaw refinement is retained. Raw selected pose and post-refinement quality are reported separately to reveal overlapping benefit.',
    'Synthetic corners with declared nominal geometry; no RGB detector, hit-rate, realtime speed acceptance, normal UI or original-program migration acceptance.',
    'Worker timings are diagnostics only under potentially shared CPU conditions.'],sourceSha256:hash(fs.readFileSync(__filename))};
const reportPath=path.join(directory,'pnp-hypothesis-report.json');fs.writeFileSync(reportPath,JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify({test:'pnp-hypothesis-research',moduleChecksPassed:true,parityFrames,historyFrames,changedFrames,report:reportPath,projectiles:0}));
