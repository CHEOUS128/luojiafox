'use strict';
// Offline comparison only. No process spawn, engine, worker, or emitted projectile.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),crypto=require('node:crypto');
const sha=x=>crypto.createHash('sha256').update(x).digest('hex');
const mean=a=>a.reduce((s,x)=>s+x,0)/a.length;
const quantile=(a,p)=>a[Math.min(a.length-1,Math.floor(a.length*p))]??null;
function resample(strata,count,seed){
 if(strata.some(g=>g.length<2))return[];
 let state=seed>>>0;const rand=()=>{state=(Math.imul(state,1664525)+1013904223)>>>0;return state/4294967296;},a=new Float64Array(count);
 for(let i=0;i<count;i++){let total=0;for(const group of strata){let s=0;for(let j=0;j<group.length;j++)s+=group[Math.floor(rand()*group.length)];total+=s/group.length;}a[i]=total/strata.length;}
 return a.sort();
}
function intervals(strata,count,seed,familyTests){
 const a=resample(strata,count,seed),bounds=alpha=>a.length?[quantile(a,alpha/2),quantile(a,1-alpha/2)]:[null,null];
 return{unadjusted95:bounds(.05),allClaimsFamily95:bounds(.05/familyTests),minimumIndependentSeedPairs:Math.min(...strata.map(g=>g.length)),
  bootstrapDraws:a.length,expectedResamplesPerAdjustedTail:count*.05/(2*familyTests),
  identicalDifferencesInStrata:strata.map(g=>g.every(x=>x===g[0])),
  inferenceStatus:strata.some(g=>g.length<2)?'not-estimable':strata.some(g=>g.length<6)?'exploratory-low-cluster-count':'descriptive-bootstrap-not-automatic-promotion'};
}
function main(argv){
 const repo=path.resolve(__dirname,'..'),base=path.join(repo,'开发记录/自瞄总评_20261202'),args=[],opts={};
 for(const a of argv){if(a.startsWith('--')){const i=a.indexOf('=');assert.ok(i>2,'Use --name=value');opts[a.slice(2,i)]=a.slice(i+1);}else args.push(a);}
 assert.ok(args.length,'Pass one or more completed campaign names/paths');
 const out=path.resolve(opts.out??path.join(base,'paired-summary')),count=Number(opts.resamples??100000);assert.ok(Number.isInteger(count)&&count>=20000&&count<=1000000);
 const bundles=args.map(n=>{const dir=path.isAbsolute(n)?n:path.join(base,n),read=name=>JSON.parse(fs.readFileSync(path.join(dir,name))),protocol=read('protocol.json'),manifest=read('manifest.json'),runs=read('runs.json'),comparison=read('comparison.json');
  assert.equal(sha(fs.readFileSync(path.join(dir,'protocol.json'))),manifest.protocolSha256,'Protocol must match pre-run manifest');
  assert.equal(comparison.protocolSha256,manifest.protocolSha256);assert.equal(comparison.schema,'whuga-campaign-comparison-v3');
  for(const key of ['registeredMatrixChecked','workerOptionsChecked','controllerOptionsChecked','pairedTrajectoryChecked','measuredCostRecomputed'])assert.equal(comparison[key],true,'V3 comparison validation missing: '+key);
  assert.equal(runs.length,protocol.runs*protocol.scenes.length*protocol.variants.length);assert.equal(comparison.validatedRuns,runs.length);
  const keys=new Set();for(const r of runs){const key=[r.scene,r.seed,r.variant].join('/');assert.ok(!keys.has(key),'Duplicate run key');keys.add(key);const old=comparison.runDiagnostics.find(x=>[x.scene,x.seed,x.variant].join('/')===key);assert.ok(old);for(const field of ['hits','shots','report'])assert.equal(r[field],old[field],'Comparison/run disagreement');}
  return{dir,protocol,manifest,runs,comparison};});
 assert.equal(new Set(bundles.map(b=>b.dir.toLowerCase())).size,bundles.length,'Do not repeat a campaign');
 assert.ok(opts.focus===undefined||opts.focus==='weak-five','Supported focus: --focus=weak-five');
 const focusScenes=['target-reversal-5m','target-reversal-8m','self-lateral-5m','both-moving-5m','random-reversal-5m'];
 const hasFocus=b=>opts.focus==='weak-five'&&focusScenes.every(n=>b.protocol.scenes.some(s=>s.name===n));
 const focusStatus=opts.focus==='weak-five'?bundles.map(b=>({campaign:b.protocol.name,available:hasFocus(b),missingScenes:focusScenes.filter(n=>!b.protocol.scenes.some(s=>s.name===n))})):[];
 const observedClaims=bundles.reduce((n,b)=>n+(b.protocol.variants.length-1)*(b.protocol.scenes.length+1+(hasFocus(b)?1:0)),0);
 const familyTests=Number(opts['family-tests']??observedClaims);assert.ok(Number.isInteger(familyTests)&&familyTests>=observedClaims,'Family size cannot omit submitted candidate/scene claims');
 const results=[],pairs=[],sources=[],checkedRuns=new Map();
 function readRun(b,r){const reportFile=path.resolve(b.dir,r.report);if(checkedRuns.has(reportFile))return checkedRuns.get(reportFile);
  const report=JSON.parse(fs.readFileSync(reportFile)),shotFile=path.join(path.dirname(reportFile),'shots.jsonl'),shots=fs.readFileSync(shotFile,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
  assert.equal(shots.length,r.shots);assert.equal(shots.filter(s=>s.hit).length,r.hits);assert.equal(report.hits,r.hits);assert.equal(report.actualEmitted,r.shots);assert.equal(new Set(shots.map(s=>s.shotId)).size,shots.length);
  assert.equal(report.config.seed,r.seed);assert.equal(report.config.runId,r.scene);assert.equal(report.config.shots,b.protocol.shots);
  const value={report,shotTimes:shots.map(s=>s.shotTime),activeShots:shots.filter(s=>s.diagnostic?.control?.active).length,activeHits:shots.filter(s=>s.hit&&s.diagnostic?.control?.active).length,
   source:{reportFile,reportSha256:sha(fs.readFileSync(reportFile)),shotsSha256:sha(fs.readFileSync(shotFile))},shots:r.shots};checkedRuns.set(reportFile,value);return value;
 }
 function makeRecord(b,candidate,scene,p){const names=scene==='__equal_scene_mean__'?b.protocol.scenes.map(s=>s.name):scene==='__weak_five_equal_mean__'?focusScenes:[scene],strata=names.map(n=>p.filter(x=>x.scene===n)),differences=strata.map(g=>g.map(x=>x.difference));
  assert.ok(strata.every(g=>g.length===b.protocol.runs));const key=[b.protocol.name,candidate,scene].join('/'),seed=parseInt(sha(key).slice(0,8),16),ci=intervals(differences,count,seed,familyTests),shots=p.reduce((n,x)=>n+x.shots,0);
  return{campaign:b.protocol.name,split:b.protocol.split,baseline:b.protocol.variants[0].name,candidate,scene,
   condition:b.protocol.common,seedPairs:p.length,seedsByScene:Object.fromEntries(strata.map((g,i)=>[names[i],g.map(x=>x.seed)])),
   shotsPerVariant:shots,beforeHits:p.reduce((n,x)=>n+x.beforeHits,0),afterHits:p.reduce((n,x)=>n+x.afterHits,0),
   beforeRate:mean(strata.map(g=>mean(g.map(x=>x.beforeHits/x.shots)))),afterRate:mean(strata.map(g=>mean(g.map(x=>x.afterHits/x.shots)))),
   difference:mean(differences.map(mean)),seedWins:p.filter(x=>x.difference>0).length,seedTies:p.filter(x=>x.difference===0).length,seedLosses:p.filter(x=>x.difference<0).length,
   beforeActiveShots:p.reduce((n,x)=>n+x.beforeActiveShots,0),afterActiveShots:p.reduce((n,x)=>n+x.afterActiveShots,0),beforeActiveHits:p.reduce((n,x)=>n+x.beforeActiveHits,0),afterActiveHits:p.reduce((n,x)=>n+x.afterActiveHits,0),
   beforeEligible:mean(strata.map(g=>mean(g.map(x=>x.beforeEligible)))),afterEligible:mean(strata.map(g=>mean(g.map(x=>x.afterEligible)))),...ci,
   promotion:false,signOfAdjustedLowerBound:ci.allClaimsFamily95[0]==null?null:Math.sign(ci.allClaimsFamily95[0])};
 }
 for(const b of bundles){
  const baseline=b.protocol.variants[0].name;
  sources.push({campaign:b.protocol.name,path:b.dir,protocolSha256:b.manifest.protocolSha256,comparisonSha256:sha(fs.readFileSync(path.join(b.dir,'comparison.json'))),runsSha256:sha(fs.readFileSync(path.join(b.dir,'runs.json'))),variants:b.protocol.variants.map(x=>x.name),scenes:b.protocol.scenes.map(x=>x.name)});
  for(const c of b.protocol.variants.slice(1)){
   const paired=[];for(const a of b.runs.filter(r=>r.variant===baseline)){
    const z=b.runs.find(r=>r.variant===c.name&&r.scene===a.scene&&r.seed===a.seed);assert.ok(z,'Missing same-scene same-seed pair');assert.equal(a.shots,z.shots);
    const ar=readRun(b,a),zr=readRun(b,z),ac={...ar.report.config},zc={...zr.report.config};delete ac.workerOptions;delete zc.workerOptions;delete ac.controllerOptions;delete zc.controllerOptions;assert.deepEqual(ac,zc,'Paired simulation configuration mismatch');
    assert.equal(ar.report.scorerTrajectorySha256,zr.report.scorerTrajectorySha256,'Paired exogenous trajectory mismatch');assert.deepEqual(ar.shotTimes,zr.shotTimes,'Emission opportunity mismatch');
    const fixed=r=>Object.fromEntries(Object.entries(r.sourceHashes).filter(([k])=>!k.startsWith('@controller')));assert.deepEqual(fixed(ar.report),fixed(zr.report),'Physics/sensor/scheduler source mismatch');
    const pair={campaign:b.protocol.name,scene:a.scene,seed:a.seed,baseline,candidate:c.name,shots:a.shots,beforeHits:a.hits,afterHits:z.hits,difference:(z.hits-a.hits)/a.shots,beforeEligible:a.eligibleRatio,afterEligible:z.eligibleRatio,
     beforeActiveShots:ar.activeShots,afterActiveShots:zr.activeShots,beforeActiveHits:ar.activeHits,afterActiveHits:zr.activeHits,beforeAgeP95:a.ageP95,afterAgeP95:z.ageP95,beforeWorkerP95:a.workerP95,afterWorkerP95:z.workerP95,beforeErrors:a.errors,afterErrors:z.errors,
     beforeSource:ar.source,afterSource:zr.source};paired.push(pair);pairs.push(pair);
   }
   for(const scene of b.protocol.scenes)results.push(makeRecord(b,c.name,scene.name,paired.filter(x=>x.scene===scene.name)));
   results.push(makeRecord(b,c.name,'__equal_scene_mean__',paired));
   if(hasFocus(b))results.push(makeRecord(b,c.name,'__weak_five_equal_mean__',paired.filter(x=>focusScenes.includes(x.scene))));
  }
 }
 const result={schema:'whuga-paired-total-summary-v1',newProjectileEmissions:0,uniqueReusedRunRecords:checkedRuns.size,uniqueReusedShotRecords:[...checkedRuns.values()].reduce((s,r)=>s+r.shots,0),
  family:{observedClaims,familyTests,nominalFamilyConfidence:.95,perClaimAlpha:.05/familyTests,definition:'one claim for each submitted campaign/candidate/scene, plus one equal-scene aggregate per candidate, plus the complete predeclared weak-five aggregate when requested and available; family-tests may be larger but never smaller',bootstrapDraws:count},
  focusGroup:opts.focus==='weak-five'?{name:'weak-five',scenes:focusScenes,weights:focusScenes.map(()=>.2),status:focusStatus}:null,
  method:'whole paired seed resampling within each scene; equal scene weight for aggregate; percentile intervals; Bonferroni across the declared full family; no cross-campaign pooling',
  promotion:false,sources,results,limitations:['Exploratory candidate selection is not undone by a post-hoc confidence interval.','Bootstrap coverage is approximate; Bonferroni does not repair too few independent seeds or degenerate seed differences.','Intervals are null below two paired seeds; fewer than six are prominently marked exploratory-low-cluster-count.','A small tail sample count makes adjusted endpoints Monte Carlo sensitive; report expectedResamplesPerAdjustedTail.','This summary rechecks counts, pairing, configurations and hashes recorded by V3 validation; full input/source/timing validation remains the separate V3 validator and input audit.','Fixed-cost campaigns do not establish computation speed benefits.','Baseline records reused across candidate comparisons count once in uniqueReusedShotRecords; derived tables add no shots.','A positive lower bound alone is never automatic promotion; view motion, held-out scenes and model/input equivalence still matter.']};
 fs.mkdirSync(out,{recursive:true});fs.writeFileSync(path.join(out,'summary.json'),JSON.stringify(result,null,2)+'\n');fs.writeFileSync(path.join(out,'paired-results.jsonl'),pairs.map(x=>JSON.stringify(x)).join('\n')+'\n');
 const fields=['campaign','split','baseline','candidate','scene','seedPairs','shotsPerVariant','beforeHits','afterHits','beforeRate','afterRate','difference','seedWins','seedTies','seedLosses','beforeActiveShots','afterActiveShots','beforeActiveHits','afterActiveHits','beforeEligible','afterEligible','minimumIndependentSeedPairs','inferenceStatus'];
 const cell=x=>'"'+String(x??'').replace(/"/g,'""')+'"';fs.writeFileSync(path.join(out,'comparison-table.csv'),[fields.concat(['unadjusted95Lower','unadjusted95Upper','family95Lower','family95Upper']).join(','),...results.map(r=>fields.map(k=>cell(r[k])).concat([...r.unadjusted95,...r.allClaimsFamily95].map(cell)).join(','))].join('\n')+'\n');
 const fmt=x=>x==null?'--':(x*100).toFixed(2),ci=x=>`[${x.map(fmt).join(', ')}]`,lines=['成对种子总对照（离线汇总，不新增发弹）',`引用 ${result.uniqueReusedRunRecords} 轮、${result.uniqueReusedShotRecords} 发；总比较声明 ${observedClaims} 项，声明家族 ${familyTests} 项。`,
  '每个场景只与同批、同场景、同种子的第一方案比较。不同批次/噪声不拼成连续提升。总体按场景等权。',
  '以下区间单位为百分点。每组少于6个配对种子标为探索；只两轮时，即使区间全为正或退化成一个点，也不能认为已经证明稳定收益。',
  opts.focus==='weak-five'?'弱项主指标固定五场：target-reversal-5m/8m、self-lateral-5m、both-moving-5m、random-reversal-5m，各权重20%；单列 __weak_five_equal_mean__，不以全场总体替代。缺场的批次不生成这一行，也不以剩余场景或0补齐。':'本次未请求弱项主指标；若用于预声明五场门槛，请加 --focus=weak-five。',
  'bootstrap 是近似描述，Bonferroni 只扩展多重比较范围，不能修复种子过少、数据泄漏或探索后选择。没有自动推荐上线。',
  'campaign | baseline→candidate | scene | 命中前→后 / 每方案发数 | 差(百分点) | 未校正95% | 全家族95% | 每场景最少种子数 | 状态'];
 for(const r of results)lines.push(`${r.campaign} | ${r.baseline}→${r.candidate} | ${r.scene} | ${r.beforeHits}→${r.afterHits}/${r.shotsPerVariant} | ${fmt(r.difference)} | ${ci(r.unadjusted95)} | ${ci(r.allClaimsFamily95)} | ${r.minimumIndependentSeedPairs} | ${r.inferenceStatus}`);
 lines.push('','paired-results.jsonl 保留每个成对种子的前后命中、有效控制阶段、误差数和记录来源SHA。summary.json 保留完整方法、比较家族、种子清单和限制。','workerP95 是原记录中的测量量；固定成本实验未按此时长运行，不可把它与固定成本命中拼成实际速度收益。');fs.writeFileSync(path.join(out,'对照汇总说明.txt'),lines.join('\r\n')+'\r\n');
 console.log(JSON.stringify({out,campaigns:bundles.length,comparisons:results.length,familyTests,uniqueReusedRunRecords:result.uniqueReusedRunRecords,uniqueReusedShotRecords:result.uniqueReusedShotRecords,newProjectileEmissions:0}));return result;
}
module.exports={mean,resample,intervals};if(require.main===module)main(process.argv.slice(2));
