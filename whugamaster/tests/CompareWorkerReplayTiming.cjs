'use strict';
// Same legal recorded packets through frozen workers. Sequential IPC only;
// no game/physics, no truth stream, no emitted projectile. Run exclusively.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),crypto=require('node:crypto');
const {spawn}=require('node:child_process'),{createInterface}=require('node:readline'),{performance}=require('node:perf_hooks');
const game=path.resolve(__dirname,'..'),evaluation=path.join(game,'开发记录/自瞄总评_20261202');
const sha=bytes=>crypto.createHash('sha256').update(bytes).digest('hex'),read=file=>JSON.parse(fs.readFileSync(file,'utf8'));
const jsonl=file=>fs.readFileSync(file,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
function keys(o,allowed,name){assert.ok(o&&typeof o==='object'&&!Array.isArray(o),name+' object');assert.ok(Object.keys(o).every(k=>allowed.includes(k)),name+' hidden field');}
function legal(p){
 keys(p,['schema','session','seq','time','reset','camera','yaw','pitch','armors','prediction'],'packet');assert.equal(p.schema,'whuga-observation-v1');assert.match(p.session,/^[a-fA-F0-9]{32}$/);assert.ok(Number.isInteger(p.seq)&&p.seq>0);assert.ok([p.time,p.yaw,p.pitch].every(Number.isFinite));assert.equal(typeof p.reset,'boolean');
 keys(p.camera,['width','height','fx','fy','cx','cy'],'camera');assert.ok(Object.values(p.camera).every(Number.isFinite));
 assert.ok(Array.isArray(p.armors));for(const a of p.armors){keys(a,['points','color','number','type','width','height'],'armor');assert.equal(a.points.length,4);assert.ok(a.points.every(c=>Array.isArray(c)&&c.length===2&&c.every(Number.isFinite)));assert.ok(Number.isFinite(a.width)&&a.width>0&&Number.isFinite(a.height)&&a.height>0);}
 keys(p.prediction,['speed','gravity','delaySeconds'],'prediction');assert.ok(Object.values(p.prediction).every(Number.isFinite));return p;
}
function canonical(x){if(Array.isArray(x))return x.map(canonical);if(x&&typeof x==='object')return Object.fromEntries(Object.keys(x).sort().map(k=>[k,canonical(x[k])]));return x;}
function normalizedLine(p){const q={...p};delete q.session;return JSON.stringify(canonical(q))+'\n';}
function stats(a){a=a.filter(Number.isFinite).sort((x,y)=>x-y);const q=p=>a[Math.min(a.length-1,Math.floor(p*a.length))]??null;return{n:a.length,mean:a.length?a.reduce((s,x)=>s+x,0)/a.length:null,p50:q(.5),p95:q(.95),p99:q(.99),min:a[0]??null,max:a.at(-1)??null};}
function rpc(exe,args){
 const child=spawn(exe,args,{cwd:path.dirname(exe),windowsHide:true}),reader=createInterface({input:child.stdout});let pending=null,closed=false,stderr='';
 const fail=e=>{if(pending){clearTimeout(pending.timer);const p=pending;pending=null;p.reject(e);}};
 child.stderr.on('data',b=>{stderr=(stderr+b).slice(-6000);});child.on('error',fail);child.on('exit',code=>{closed=true;fail(Error('worker exit '+code+': '+stderr));});
 reader.on('line',line=>{if(!pending)return;const p=pending;pending=null;clearTimeout(p.timer);try{const response=JSON.parse(line),finished=performance.now();p.resolve({response,wallMs:finished-p.started});}catch(e){p.reject(e);}});
 return{ask(line){assert.ok(!pending&&!closed,'one active RPC');return new Promise((resolve,reject)=>{const p={resolve,reject,timer:null,started:0};pending=p;p.timer=setTimeout(()=>{fail(Error('RPC timeout '+stderr));child.kill();},30000);p.started=performance.now();child.stdin.write(line+'\n');});},
  async close(){child.stdin.end();if(!closed)await new Promise(resolve=>{const t=setTimeout(()=>{if(!closed)child.kill();resolve();},3000);child.once('exit',()=>{clearTimeout(t);resolve();});});reader.close();}};
}
function pairStatistics(rows){
 const processBefore=stats(rows.map(r=>r.before.processingMs)),processAfter=stats(rows.map(r=>r.after.processingMs)),wallBefore=stats(rows.map(r=>r.before.wallMs)),wallAfter=stats(rows.map(r=>r.after.wallMs));
 return{frames:rows.length,beforeProcessingMs:processBefore,afterProcessingMs:processAfter,beforeWallMs:wallBefore,afterWallMs:wallAfter,
  processingAfterMinusBeforeMs:stats(rows.filter(r=>Number.isFinite(r.before.processingMs)&&Number.isFinite(r.after.processingMs)).map(r=>r.after.processingMs-r.before.processingMs)),
  wallAfterMinusBeforeMs:stats(rows.map(r=>r.after.wallMs-r.before.wallMs)),processingMeanSpeedRatio:processAfter.mean>0?processBefore.mean/processAfter.mean:null,wallMeanSpeedRatio:wallAfter.mean>0?wallBefore.mean/wallAfter.mean:null};
}
async function main(argv){
 const opts={};for(const a of argv){const i=a.indexOf('=');assert.ok(a.startsWith('--')&&i>2,'Use --name=value');opts[a.slice(2,i)]=a.slice(i+1);}
 const campaign=path.resolve(opts.campaign??path.join(evaluation,'timing-uniform-measured')),out=path.resolve(opts.out??path.join(evaluation,'same-input-replay-timing'));
 assert.ok(!fs.existsSync(out),'Fresh output directory required');
 const warmup=Number(opts.warmup??20),limit=Number(opts.frames??180),segmentsPerScene=Number(opts.segments??2);assert.equal(warmup,20,'This protocol fixes first 20 frames as warmup');assert.ok(Number.isInteger(limit)&&limit>warmup&&limit<=1000);assert.ok(Number.isInteger(segmentsPerScene)&&segmentsPerScene>0&&segmentsPerScene<=4);
 const protocol=read(path.join(campaign,'protocol.json')),manifest=read(path.join(campaign,'manifest.json')),runs=read(path.join(campaign,'runs.json'));assert.equal(manifest.schema,'whuga-campaign-manifest-v3');assert.equal(sha(fs.readFileSync(path.join(campaign,'protocol.json'))),manifest.protocolSha256);
 const names=['original','sqpnp','bounded-yaw','direct','uv'];assert.ok(names.every(n=>manifest.variants.some(v=>v.name===n)));const scenes=['target-reversal-5m','static-5m','spin-5m'];
 const segments=[];for(const scene of scenes){const originals=runs.filter(r=>r.scene===scene&&r.variant==='original').sort((a,b)=>a.seed-b.seed).slice(0,segmentsPerScene);assert.equal(originals.length,segmentsPerScene);
  for(const row of originals){const reportFile=path.join(campaign,row.report),frameFile=path.join(path.dirname(reportFile),'frames.jsonl'),packets=jsonl(frameFile).filter(r=>r.kind==='request').map(r=>legal(r.packet)).slice(0,limit);assert.ok(packets.length>warmup);
   assert.equal(packets[0].reset,true,'Each segment must start from original track initialization');for(let i=1;i<packets.length;i++){assert.ok(packets[i].time>=packets[i-1].time);assert.ok(packets[i].seq>packets[i-1].seq);}
   segments.push({id:scene+'-'+row.seed,scene,seed:row.seed,sourceFrameFile:frameFile,sourceFramesSha256:sha(fs.readFileSync(frameFile)),packets,inputSha256ExcludingSession:sha(packets.map(normalizedLine).join(''))});
  }
 }
 fs.mkdirSync(out,{recursive:true});const runtimes={};for(const name of names){const pinned=manifest.variants.find(v=>v.name===name),dir=path.join(out,'runtime',name);fs.mkdirSync(dir,{recursive:true});assert.ok(pinned.artifacts?.worker);
  const artifacts={};for(const key of ['worker',...Object.keys(pinned.dependencyHashes)]){const a=pinned.artifacts[key];assert.ok(a,'Frozen artifact required: '+name+'/'+key);const source=path.join(campaign,a.path),bytes=fs.readFileSync(source);assert.equal(sha(bytes),a.sha256);assert.equal(a.sha256,key==='worker'?pinned.workerSha256:pinned.dependencyHashes[key]);const dest=path.join(dir,path.basename(a.path));fs.writeFileSync(dest,bytes);artifacts[key]={path:dest,sha256:a.sha256};}
  runtimes[name]={name,exe:artifacts.worker.path,artifacts};
 }
 const trace=[],orders=[],inputProof=[],segmentsInfo=[];let failure=null;
 try{for(let s=0;s<segments.length;s++){
  const segment=segments[s],rotation=Math.floor(s/2)%names.length,forward=names.slice(rotation).concat(names.slice(0,rotation)),order=s%2?forward.slice().reverse():forward;orders.push({segment:segment.id,order});
  segmentsInfo.push({...segment,packets:undefined,frames:segment.packets.length,warmupFrames:warmup});fs.writeFileSync(path.join(out,segment.id+'-source-requests.jsonl'),segment.packets.map(p=>JSON.stringify(p)).join('\n')+'\n');
  for(let rank=0;rank<order.length;rank++){
   const name=order[rank],row=runs.find(r=>r.scene===segment.scene&&r.seed===segment.seed&&r.variant===name);assert.ok(row);const report=read(path.join(campaign,row.report)),pinned=manifest.variants.find(v=>v.name===name);
   assert.equal(report.workerSha256,pinned.workerSha256);assert.deepEqual(report.workerDependencyHashes,pinned.dependencyHashes);assert.deepEqual(report.workerArgs,['--tracking=baseline','--motion-gate',...pinned.options]);
   const session=crypto.randomUUID().replaceAll('-',''),packets=segment.packets.map(p=>({...p,session})),inputHash=sha(packets.map(normalizedLine).join(''));assert.equal(inputHash,segment.inputSha256ExcludingSession);
   const lines=packets.map(p=>JSON.stringify(p)),worker=rpc(runtimes[name].exe,report.workerArgs),part=[];
   try{for(let i=0;i<lines.length;i++){const measured=await worker.ask(lines[i]),r=measured.response;part.push({segment:segment.id,scene:segment.scene,seed:segment.seed,variant:name,executionRank:rank,frameIndex:i,seq:packets[i].seq,time:packets[i].time,warmup:i<warmup,
     wallMs:measured.wallMs,processingMs:Number.isFinite(r.processingMs)?r.processingMs:null,valid:r.valid===true,controlEligible:r.controlEligible===true,status:r.status??'',observationCount:r.observationCount??null,error:r.error??null});}}
   finally{await worker.close();}
   trace.push(...part);inputProof.push({segment:segment.id,variant:name,session,frames:packets.length,inputSha256ExcludingSession:inputHash,sourceFrameSha256:segment.sourceFramesSha256,workerArgs:report.workerArgs,workerSha256:pinned.workerSha256});
   // Persist only between segments/variants, outside every per-frame timed RPC.
   fs.writeFileSync(path.join(out,segment.id+'-'+name+'.jsonl'),part.map(r=>JSON.stringify(r)).join('\n')+'\n');
  }
 }}catch(e){failure=e.stack;}
 const measured=trace.filter(r=>!r.warmup),byKey=new Map(measured.map(r=>[[r.segment,r.variant,r.frameIndex].join('/'),r])),comparisons=[];
 for(const name of names.slice(1)){
  const paired=measured.filter(r=>r.variant===name).map(after=>({after,before:byKey.get([after.segment,'original',after.frameIndex].join('/'))})).filter(r=>r.before);
  const summarize=p=>({allFrames:pairStatistics(p),bothValid:pairStatistics(p.filter(r=>r.before.valid&&r.after.valid)),bothControlEligible:pairStatistics(p.filter(r=>r.before.controlEligible&&r.after.controlEligible)),
   baselineValid:p.filter(r=>r.before.valid).length,candidateValid:p.filter(r=>r.after.valid).length,baselineControlEligible:p.filter(r=>r.before.controlEligible).length,candidateControlEligible:p.filter(r=>r.after.controlEligible).length});
  comparisons.push({baseline:'original',candidate:name,...summarize(paired),perSegment:segments.map(s=>({segment:s.id,scene:s.scene,seed:s.seed,...summarize(paired.filter(r=>r.after.segment===s.id))}))});
 }
 const summary={schema:'whuga-same-input-replay-timing-v1',newProjectileEmissions:0,completed:!failure,failure,campaign,protocolSha256:manifest.protocolSha256,sourceScriptSha256:sha(fs.readFileSync(__filename)),
  warmupFramesPerWorkerSegment:warmup,maxFramesPerSegment:limit,segments:segmentsInfo,orders,inputProof,runtimes,frameRecords:trace.length,measuredFrameRecords:measured.length,comparisons,
  protocol:['Only original recorded legal request packets are replayed; no game, scorer truth or future trajectory is loaded.','Every worker receives the same packets in original order; only the fresh session is replaced. Canonical SHA excludes session only.','Exactly one worker process and one RPC are active at a time; worker internal threading/configuration is unchanged.','Forward/reversed rotated orders alternate across segments; process launch and first 20 frames are excluded.','Wall time includes stdin/stdout transport and response JSON parsing; processingMs is the worker-reported internal service time.','No delays or capture timestamps are rewritten to match replay processing cost. This isolates same-input service cost, not a new closed-loop hit experiment.'],
  limitations:['Same packets do not guarantee identical internal tracking/association/planning branches. Even both-valid or both-controlEligible subsets cannot isolate the PnP kernel alone.','Six sequential segments are a small descriptive sample; no speedup significance or thermal/hardware generalization is claimed.','A failed/invalid tracker can do less work. Always inspect total, both-valid and both-controlEligible statistics together.','Direct output retains MPC computation in this implementation; do not claim a removed-MPC kernel speedup.','This replay does not predict actual gameplay hit rates or substitute for exclusive measured/realtime closed-loop checks.']};
 fs.writeFileSync(path.join(out,'summary.json'),JSON.stringify(summary,null,2)+'\n');fs.writeFileSync(path.join(out,'all-frames.jsonl'),trace.map(r=>JSON.stringify(r)).join('\n')+'\n');
 const fields=['segment','scene','seed','variant','executionRank','frameIndex','seq','time','warmup','wallMs','processingMs','valid','controlEligible','status','observationCount','error'];const cell=v=>'"'+String(v??'').replace(/"/g,'""')+'"';fs.writeFileSync(path.join(out,'per-frame.csv'),[fields.join(','),...trace.map(r=>fields.map(k=>cell(r[k])).join(','))].join('\n')+'\n');
 const fmt=x=>x==null?'--':x.toFixed(4),text=['同输入计算耗时回放（新增发弹0）',`完成：${!failure}；段数 ${segmentsInfo.length}；实际保存 ${trace.length} 帧。每段每worker前20帧仅热身。`,
  '原始视野数据固定，只改变算法实现；session重新随机，其余输入SHA一致。统计不把失锁后的少算工作直接叫作PnP加速。',
  '候选 | 帧子集 | 配对帧数 | 原内部均值/P95 ms | 候选内部均值/P95 ms | 原RPC均值 ms | 候选RPC均值 ms'];
 for(const c of comparisons)for(const subset of ['allFrames','bothValid','bothControlEligible']){const v=c[subset];text.push(`${c.candidate} | ${subset} | ${v.frames} | ${fmt(v.beforeProcessingMs.mean)}/${fmt(v.beforeProcessingMs.p95)} | ${fmt(v.afterProcessingMs.mean)}/${fmt(v.afterProcessingMs.p95)} | ${fmt(v.beforeWallMs.mean)} | ${fmt(v.afterWallMs.mean)}`);}
 text.push('','这衡量同输入下整条worker路径的耗时；仍不是单独PnP内核微基准。控制有效帧交集为空时显示--，不能以0ms代替。',failure??'');fs.writeFileSync(path.join(out,'同输入耗时说明.txt'),text.join('\r\n')+'\r\n');
 console.log(JSON.stringify({out,completed:!failure,segments:segmentsInfo.length,frameRecords:trace.length,newProjectileEmissions:0}));if(failure)process.exitCode=2;return summary;
}
module.exports={legal,canonical,normalizedLine,stats,pairStatistics};if(require.main===module)main(process.argv.slice(2)).catch(e=>{console.error(e.stack);process.exitCode=1;});
