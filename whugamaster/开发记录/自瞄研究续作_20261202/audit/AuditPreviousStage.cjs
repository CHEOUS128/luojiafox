'use strict';
// Independent read-only audit of the four previous-stage main suites.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto'),assert=require('node:assert/strict');
const Module=require('node:module'),zlib=require('node:zlib');
const root=path.resolve(__dirname,'../../..'),old=path.join(root,'开发记录/自瞄研究_20261202');
const names=['screen-intercept-fixed-v2','screen-intercept-measured','screen-pnp-measured','screen-measurement-measured'];
const hash=b=>crypto.createHash('sha256').update(b).digest('hex'),json=p=>JSON.parse(fs.readFileSync(p,'utf8'));
const index=json(path.join(old,'harness-source-index.json')),snapshots=new Map(index.snapshots.map(s=>[s.source+'|'+s.sha256,s]));
const text=p=>fs.existsSync(p)?fs.readFileSync(p,'utf8'):zlib.gunzipSync(fs.readFileSync(p+'.gz')).toString('utf8');
const rows=p=>text(p).trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const near=(a,b,tolerance=1e-10)=>assert.ok(Number.isFinite(a)&&Number.isFinite(b)&&Math.abs(a-b)<=tolerance,`${a} != ${b}`);
function legal(packet){
  assert.deepEqual(Object.keys(packet).sort(),['schema','session','seq','time','reset','camera','yaw','pitch','armors','prediction'].sort());
  assert.deepEqual(Object.keys(packet.camera).sort(),['width','height','fx','fy','cx','cy'].sort());
  assert.deepEqual(Object.keys(packet.prediction).sort(),['speed','gravity','delaySeconds'].sort());
  for(const a of packet.armors)assert.deepEqual(Object.keys(a).sort(),['points','color','number','type','width','height'].sort());
}
let checks=0;const check=f=>{f();checks++;};
const moduleCache=new Map();
function frozenModule(source,sha){
  const key=source+'|'+sha;if(moduleCache.has(key))return moduleCache.get(key);
  const entry=snapshots.get(key);assert.ok(entry,'recorded source has a saved snapshot: '+key);
  const p=path.join(old,entry.snapshot),body=fs.readFileSync(p);assert.equal(hash(body),sha);
  const m=new Module(path.join(root,source),module);m.filename=path.join(root,source);m.paths=Module._nodeModulePaths(path.dirname(m.filename));
  m._compile(body.toString('utf8'),m.filename);moduleCache.set(key,m.exports);return m.exports;
}
function interval(groups,next){
  const draws=[];for(let i=0;i<20000;i++){let sum=0;for(const g of groups){let x=0;for(let j=0;j<g.length;j++)x+=g[Math.floor(next()*g.length)];sum+=x/g.length;}draws.push(sum/groups.length);}
  draws.sort((a,b)=>a-b);return [draws[500],draws[19500]];
}
const suites=[];
let totalShots=0,totalRequests=0,totalResults=0,maxProjectionError=0,maxSnapshotVsCaptureYaw=0;const sourceCoverageGaps=[];
for(const name of names){
  const directory=path.join(old,name),protocol=json(path.join(directory,'protocol.json')),runs=json(path.join(directory,'runs.json')),comparison=json(path.join(directory,'comparison.json'));
  check(()=>assert.equal(runs.length,protocol.scenes.length*protocol.runs*protocol.variants.length));
  const seen=new Set(),audited=[],rawByKey=new Map();
  for(const r of runs){
    const key=`${r.scene}/${r.seed}/${r.variant}`;check(()=>assert.ok(!seen.has(key),'unique scene/seed/variant'));seen.add(key);
    const reportPath=path.join(directory,r.report),report=json(reportPath),base=path.dirname(reportPath);
    check(()=>assert.equal(report.workerSha256,protocol.workerHash));
    let sourceMatches=0;
    for(const [source,sha]of Object.entries(report.sourceHashes)){
      const entry=snapshots.get(source+'|'+sha);check(()=>assert.ok(entry,'missing frozen source '+source));
      check(()=>assert.equal(hash(fs.readFileSync(path.join(old,entry.snapshot))),sha));sourceMatches++;
    }
    const runtime=frozenModule('tests/aim-research-runtime.cjs',report.sourceHashes['tests/aim-research-runtime.cjs']);
    const important=['tests/aim-research-contract.cjs','autoaim_bridge/tests/game-body-geometry.cjs','tests/ExportBodyCatalog.cs','src/ArcadeBody.cs'];
    const missing=important.filter(p=>!report.sourceHashes[p]);if(missing.length)sourceCoverageGaps.push({run:key,suite:name,missingRecordedHashes:missing});
    const shot=rows(path.join(base,'shots.jsonl')),frames=rows(path.join(base,'frames.jsonl')),truth=rows(path.join(base,'scorer-truth.jsonl'));
    const truthByTick=new Map(truth.map(t=>[t.tick,t])),requests=new Map();
    check(()=>assert.equal(shot.length,report.actualEmitted));check(()=>assert.equal(shot.length,report.scheduledShots));
    check(()=>assert.equal(shot.filter(s=>s.hit).length,report.hits));check(()=>assert.equal(r.hits,report.hits));
    check(()=>near(report.hitRate,report.hits/report.actualEmitted));check(()=>assert.equal(r.shots,shot.length));
    check(()=>assert.equal(new Set(shot.map(s=>s.shotId)).size,shot.length));
    for(let i=0;i<shot.length;i++){check(()=>near(shot[i].shotTime,2+i*.5));check(()=>assert.ok(shot[i].resolveTime>=shot[i].shotTime));}
    let previousRequestTime=-1,requestCount=0,resultCount=0;
    const inputHasher=crypto.createHash('sha256');
    for(const event of frames){
      if(event.kind==='request'){
        const p=event.packet;inputHasher.update(JSON.stringify(p)+'\n');requests.set(p.seq,event);requestCount++;
        check(()=>legal(p));check(()=>near(p.time,event.captureTick/60));
        check(()=>near(p.prediction.delaySeconds,(event.startTick-event.captureTick)/60));
        check(()=>assert.ok(p.time>previousRequestTime));previousRequestTime=p.time;
        const expectedArrival=event.captureTick+Math.ceil(report.config.transportMs*.06-1e-10);
        check(()=>assert.ok(event.startTick>=expectedArrival));
        const latestCapture=Math.min(Math.floor((event.startTick-Math.ceil(report.config.transportMs*.06-1e-10))/report.config.observationTicks)*report.config.observationTicks,
          120+report.config.shots*30-report.config.observationTicks);
        check(()=>assert.equal(event.captureTick,latestCapture,'latest available frame is selected'));
        const state=truthByTick.get(event.captureTick);check(()=>assert.ok(state,'capture has a truth-side sensor state'));
        const expected=runtime.projectVisible(state,{yaw:p.yaw,pitch:p.pitch},{seed:report.config.seed,frame:event.captureTick,noisePixels:report.config.noisePixels,shuffle:report.config.shuffle});
        const canonical={armors:[]};
        check(()=>assert.equal(expected.length,p.armors.length));
        for(const a of p.armors){const match=expected.find(b=>b.points.every((pt,k)=>pt.every((n,j)=>Math.abs(n-a.points[k][j])<1e-9)));check(()=>assert.ok(match,'a physical projection matches without using list order'));canonical.armors.push(match);}
        for(let a=0;a<p.armors.length;a++){
          for(let k=0;k<4;k++)for(let j=0;j<2;j++){
            const delta=Math.abs(canonical.armors[a].points[k][j]-p.armors[a].points[k][j]);maxProjectionError=Math.max(maxProjectionError,delta);
            check(()=>near(canonical.armors[a].points[k][j],p.armors[a].points[k][j],1e-9));
          }
          check(()=>assert.equal(canonical.armors[a].width,p.armors[a].width));check(()=>assert.equal(canonical.armors[a].height,p.armors[a].height));
        }
        maxSnapshotVsCaptureYaw=Math.max(maxSnapshotVsCaptureYaw,Math.abs(Math.atan2(Math.sin(p.yaw-state.observer.yaw),Math.cos(p.yaw-state.observer.yaw))));
      } else if(event.kind==='result'){
        resultCount++;const request=requests.get(event.frameId);check(()=>assert.ok(request,'result refers to an already submitted frame'));
        check(()=>assert.equal(event.captureTick,request.captureTick));check(()=>assert.equal(event.startTick,request.startTick));
        const service=report.config.clock==='fixed'?report.config.extraComputeMs:event.wallRpcMs+report.config.extraComputeMs;
        check(()=>near(event.chargedServiceMs,service,1e-7));
        const due=event.startTick+Math.ceil(service*.06-1e-10);check(()=>assert.equal(event.dueTick,due));
        check(()=>assert.ok(event.applyTick>=due,'completion cannot publish in the past'));
        check(()=>near(event.ageMs,(event.applyTick-event.captureTick)/60*1000,1e-7));
        if(event.response.planningTime!==undefined)check(()=>near(event.response.planningTime,event.startTick/60,1e-9));
        if(event.response.predictionDelaySeconds!==undefined)check(()=>near(event.response.predictionDelaySeconds,request.packet.prediction.delaySeconds,1e-9));
      }
    }
    check(()=>assert.equal(inputHasher.digest('hex'),report.inputSha256));
    check(()=>assert.equal(requestCount,report.workerFrames));check(()=>assert.equal(resultCount,report.deliveredResults));
    const record={key,hits:report.hits,shots:shot.length,requests:requestCount,results:resultCount,sourceMatches,
      workerErrors:report.workerErrors,shotTimes:shot.map(s=>s.shotTime),config:report.config,sourceHashes:report.sourceHashes};
    audited.push(record);rawByKey.set(key,record);totalShots+=shot.length;totalRequests+=requestCount;totalResults+=resultCount;
  }
  let rng=20261202;const next=()=>{rng=(Math.imul(rng,1664525)+1013904223)>>>0;return rng/4294967296;};
  const groups=[];
  for(const scene of protocol.scenes.map(s=>s[0])){
    const diffs=[];let ah=0,bh=0,n=0;
    for(const a of audited.filter(r=>r.key.startsWith(scene+'/')&&r.key.endsWith('/'+protocol.variants[0]))){
      const b=rawByKey.get(a.key.slice(0,-protocol.variants[0].length)+protocol.variants[1]);check(()=>assert.ok(b));
      const omitted=new Set(['intercept','pnp','measurement']);
      for(const key of Object.keys(a.config))if(!omitted.has(key))check(()=>assert.deepEqual(a.config[key],b.config[key]));
      check(()=>assert.deepEqual(a.sourceHashes,b.sourceHashes));check(()=>assert.deepEqual(a.shotTimes,b.shotTimes));
      diffs.push(b.hits/b.shots-a.hits/a.shots);ah+=a.hits;bh+=b.hits;n+=a.shots;
    }
    const saved=comparison.totals.find(t=>t.scene===scene);check(()=>assert.equal(saved.beforeHits,ah));check(()=>assert.equal(saved.afterHits,bh));
    check(()=>assert.equal(saved.shotsPerVariant,n));const ci=interval([diffs],next);
    check(()=>near(saved.bootstrap95[0],ci[0]));check(()=>near(saved.bootstrap95[1],ci[1]));groups.push(diffs);
  }
  const ci=interval(groups,next),mean=groups.reduce((s,g)=>s+g.reduce((a,b)=>a+b,0)/g.length,0)/groups.length;
  check(()=>near(comparison.meanDifference,mean));check(()=>near(comparison.bootstrap95[0],ci[0]));check(()=>near(comparison.bootstrap95[1],ci[1]));
  suites.push({name,runs:audited.length,shots:audited.reduce((n,r)=>n+r.shots,0),meanDifference:mean,bootstrap95:ci,passed:true});
}
check(()=>assert.equal(totalShots,8400));
const result={schema:'whuga-independent-stage-audit-v1',passed:true,checks,totalShots,totalRequests,totalResults,maxProjectionErrorPixels:maxProjectionError,
  maxSnapshotVsCaptureYawRadians:maxSnapshotVsCaptureYaw,suites,sourceCoverageGaps,
  findings:[
    'Every legal request reprojection used its own capture-tick target/observer positions and packet yaw/pitch; no image/pose inconsistency found inside the analytic sensor tier.',
    'The independent synthetic view is advanced before the next sensor exposure, whereas the fixture snapshot reports its previously applied yaw; this is a declared interval-start view convention, not the production RGB camera path.',
    'Game registers projectile birth at (tick-1)/60 and advances target/projectile together over that interval; uniformly spaced shot labels match the controller fixture.',
    'Measured mode accounts for actual worker RPC cost but does not charge all sensor-generation/logging/game-RPC overhead; it is an event-time worker-cost model, not complete wall-time deployment latency.',
    'Known class and actual panel dimensions remain oracle assumptions of this tier. No true position/velocity/world ID fields entered submitted worker packets.',
    'All recorded source hashes match saved bytes, but some early reports omit transitive dependency hashes; this is a provenance coverage gap, not evidence that these bytes changed.',
    'Screening intervals are exploratory and do not correct selection across tested candidates; no promotion is established.'
  ],limitations:['No RGB detector/GPU/normal EXE execution','No independent re-simulation of collision labels; this audit verifies stored per-shot labels against stored totals and source contracts','No OS process-isolation proof','No independent holdout','No physical device or original full-entry build'],
  readOnlyPreviousStage:true};
fs.mkdirSync(__dirname,{recursive:true});fs.writeFileSync(path.join(__dirname,'previous-stage-audit.json'),JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify({passed:true,checks,totalShots,totalRequests,totalResults,maxProjectionErrorPixels:maxProjectionError,suites}));
