'use strict';
// Offline evidence inventory only. Never starts a game/worker or emits a shot.
// Write this script during measured runs; run it only after timing is released.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),crypto=require('node:crypto');
const game=path.resolve(__dirname,'..'),repo=path.dirname(game),defaultEval=path.join(game,'开发记录/自瞄总评_20261202');
const hash=bytes=>crypto.createHash('sha256').update(bytes).digest('hex');
const readJson=file=>JSON.parse(fs.readFileSync(file,'utf8').replace(/^\uFEFF/,''));
const slash=p=>p.replaceAll('\\','/'),exists=f=>fs.existsSync(f);
function writeJson(file,value){fs.writeFileSync(file,JSON.stringify(value,null,2)+'\n');}
function csv(file,fields,rows){const cell=v=>'"'+String(v??'').replace(/"/g,'""')+'"';fs.writeFileSync(file,[fields.map(cell).join(','),...rows.map(r=>fields.map(k=>cell(r[k])).join(','))].join('\r\n')+'\r\n');}
function inspectJsonLines(file,kind){
 const bytes=fs.readFileSync(file),text=bytes.toString('utf8').replace(/^\uFEFF/,''),records=[];let nonemptyLines=0,physicalLines=0,requests=0,results=0;
 for(const line of text.split(/\r?\n/)){physicalLines++;if(!line.trim())continue;nonemptyLines++;const item=JSON.parse(line);
  if(kind==='shots')records.push({line:physicalLines,shotId:item.shotId,hit:item.hit,shotTime:item.shotTime,hitTime:item.hitTime??null});
  if(kind==='frames'){if(item.kind==='request')requests++;if(item.kind==='result')results++;}
 }
 return{path:path.resolve(file),bytes:bytes.length,sha256:hash(bytes),nonemptyLines,requests:kind==='frames'?requests:undefined,results:kind==='frames'?results:undefined,records};
}
function verifyProtected(evaluation,opts,out){
 const manifestFile=path.resolve(opts['protected-manifest']??path.join(evaluation,'baseline/protected.json'));
 const protectedRoot=path.resolve(opts['protected-root']??repo),expected=Number(opts['expected-protected']??579);
 const beforeFile=path.resolve(opts['history-before']??path.join(evaluation,'baseline/history-before.txt'));
 const historyFile=path.resolve(opts['history-file']??path.join(game,'开发记录/自瞄开发历史.txt'));
 const result={schema:'whuga-protected-source-verification-v1',newProjectileEmissions:0,manifestFile,protectedRoot,expectedProtectedCount:expected,status:'not-verified',files:[],history:{beforeFile,historyFile,status:'not-verified'}};
 try{
  const manifestBytes=fs.readFileSync(manifestFile),manifest=JSON.parse(manifestBytes.toString('utf8').replace(/^\uFEFF/,''));result.manifestSha256=hash(manifestBytes);
  assert.equal(manifest.schema,'whuga-evaluation-baseline-v1');assert.ok(Array.isArray(manifest.protected));assert.ok(Number.isInteger(expected)&&expected>0);
  result.actualProtectedCount=manifest.protected.length;result.expectedCountMatches=manifest.protected.length===expected;
  const seen=new Set();for(const entry of manifest.protected){
   assert.equal(typeof entry.path,'string');assert.match(entry.sha256,/^[a-fA-F0-9]{64}$/);assert.ok(Number.isInteger(entry.bytes)&&entry.bytes>=0);
   const file=path.resolve(protectedRoot,entry.path),key=file.toLowerCase();assert.ok(!seen.has(key),'Duplicate protected path: '+entry.path);seen.add(key);
   const row={relativePath:slash(entry.path),path:file,expectedBytes:entry.bytes,expectedSha256:entry.sha256.toLowerCase(),status:'not-verified'};
   try{const bytes=fs.readFileSync(file);row.actualBytes=bytes.length;row.actualSha256=hash(bytes);row.status=row.actualBytes===row.expectedBytes&&row.actualSha256===row.expectedSha256?'unchanged':'changed';}
   catch(e){row.status='missing-or-unreadable';row.error=e.message;}result.files.push(row);
  }
  result.unchanged=result.files.filter(r=>r.status==='unchanged').length;result.changed=result.files.filter(r=>r.status==='changed').length;result.missing=result.files.filter(r=>r.status==='missing-or-unreadable').length;
  result.status=result.expectedCountMatches&&result.unchanged===manifest.protected.length?'passed':'failed';
 }catch(e){result.status='failed';result.error=e.stack;}
 try{const before=fs.readFileSync(beforeFile),now=fs.readFileSync(historyFile),prefixUnchanged=now.length>=before.length&&now.subarray(0,before.length).equals(before);
  result.history={...result.history,beforeBytes:before.length,currentBytes:now.length,appendedBytes:now.length-before.length,beforeSha256:hash(before),currentSha256:hash(now),prefixUnchanged,status:prefixUnchanged?'passed':'failed'};
 }catch(e){result.history.status='failed';result.history.error=e.message;}
 result.overallPassed=result.status==='passed'&&result.history.status==='passed';
 writeJson(path.join(out,'protected-source-verification.json'),result);
 csv(path.join(out,'protected-source-verification.csv'),['relativePath','path','expectedBytes','actualBytes','expectedSha256','actualSha256','status','error'],result.files);
 const note=[`保护文件核验：${result.status}；期望 ${expected} 个，实际 ${result.actualProtectedCount??'未读取'} 个。`,`未变化 ${result.unchanged??0}；变化 ${result.changed??0}；缺失/不可读 ${result.missing??0}。`,
  `自瞄历史旧字节前缀：${result.history.status}；新增字节 ${result.history.appendedBytes??'未读取'}。`,
  '本核验独立于发弹数和命中统计。保护文件发生变化或历史前缀被改写时，不会伪装成通过。',result.error??'',result.history.error??''];fs.writeFileSync(path.join(out,'保护文件与历史核验.txt'),note.join('\r\n')+'\r\n');return result;
}
function main(argv){
 const opts={};for(const a of argv){assert.ok(a.startsWith('--'),'Use --name=value or --include-smoke');const i=a.indexOf('=');opts[a.slice(2,i<0?undefined:i)]=i<0?true:a.slice(i+1);}
 const evaluation=path.resolve(opts.eval??defaultEval),out=path.resolve(opts.out??path.join(evaluation,'evidence-index'));fs.mkdirSync(out,{recursive:true});
 const protectedResult=verifyProtected(evaluation,opts,out);if(opts['protected-only']){console.log(JSON.stringify({out,protectedPassed:protectedResult.overallPassed,newProjectileEmissions:0}));return;}
 const found=[],excluded=[],problems=[],rounds=[],fileIndex=[],shotIndex=[],runKeys=new Set(),reportPaths=new Set();
 function inspectRun(reportFile,context,expectedRow){
  const key=[context.campaign,context.scene,context.seed,context.variant].join('/'),reportPath=path.resolve(reportFile),pathKey=reportPath.toLowerCase();
  assert.ok(!runKeys.has(key),'Duplicate physical run key: '+key);assert.ok(!reportPaths.has(pathKey),'Same report counted twice: '+reportPath);
  const reportBytes=fs.readFileSync(reportPath),report=JSON.parse(reportBytes.toString('utf8').replace(/^\uFEFF/,'')),dir=path.dirname(reportPath);
  // Always read siblings, not a copied diagnostic's old absolute paths. This
  // prevents a tamper copy from redirecting an inventory into another run.
  const shots=inspectJsonLines(path.join(dir,'shots.jsonl'),'shots'),frames=inspectJsonLines(path.join(dir,'frames.jsonl'),'frames'),truth=inspectJsonLines(path.join(dir,'scorer-truth.jsonl'),'truth');
  const expectedShots=expectedRow?.shots??report.actualEmitted;assert.ok(Number.isInteger(expectedShots)&&expectedShots>=0,'Actual emitted count must be explicit');
  assert.equal(shots.nonemptyLines,expectedShots,'Resolved shot record count must equal actual emissions');assert.equal(report.actualEmitted,expectedShots);
  assert.ok(shots.records.every(s=>s.shotId!==undefined),'Missing shotId');assert.equal(new Set(shots.records.map(s=>String(s.shotId))).size,shots.records.length,'Duplicate shotId in physical run');
  assert.ok(shots.records.every(s=>typeof s.hit==='boolean'),'Every emitted shot needs an explicit hit/miss');const hits=shots.records.filter(s=>s.hit).length;
  assert.equal(report.hits,hits);if(expectedRow)assert.equal(expectedRow.hits,hits);
  assert.ok(frames.nonemptyLines>0&&truth.nonemptyLines>0,'Missing frames or independent scorer truth');
  runKeys.add(key);reportPaths.add(pathKey);
  const rr={...context,runKey:key,reportPath,reportRelativeToEvaluation:slash(path.relative(evaluation,reportPath)),reportSha256:hash(reportBytes),actualShots:shots.nonemptyLines,hits,misses:shots.nonemptyLines-hits,
   hitRate:shots.nonemptyLines?hits/shots.nonemptyLines:null,workerSha256:report.workerSha256??'',controllerSha256:report.controllerSha256??'',clock:report.config?.clock??'',geometryMode:report.config?.geometryMode??'',
   noisePixels:report.config?.noisePixels??'',role:report.config?.role??'',motion:report.config?.motion??'',shooterMotion:report.config?.shooterMotion??'',distance:report.config?.distance??'',
   inputRequests:frames.requests,algorithmResults:frames.results,truthRecords:truth.nonemptyLines,eligibleRatio:expectedRow?.eligibleRatio??null,errors:expectedRow?.errors??report.errors?.length??null,
   declaredTrajectorySha256:report.scorerTrajectorySha256??''};
  const files={runKey:key,campaign:context.campaign,category:context.category,scene:context.scene,seed:context.seed,variant:context.variant,actualShots:shots.nonemptyLines,hits,reportPath,reportSha256:rr.reportSha256};
  for(const[k,item]of Object.entries({shots,frames,scorerTruth:truth}))Object.assign(files,{[k+'Path']:item.path,[k+'RelativeToEvaluation']:slash(path.relative(evaluation,item.path)),[k+'Sha256']:item.sha256,[k+'Bytes']:item.bytes,[k+'Lines']:item.nonemptyLines});
  const perShot=shots.records.map(s=>({runKey:key,campaign:context.campaign,category:context.category,scene:context.scene,seed:context.seed,variant:context.variant,shotId:s.shotId,shotTime:s.shotTime,hit:s.hit,hitTime:s.hitTime,
   shotsRelativeToEvaluation:files.shotsRelativeToEvaluation,shotsSha256:shots.sha256,line:s.line}));
  return{round:rr,files,shotRows:perShot};
 }
 function inspectCampaign(dir,category){
  const manifestFile=path.join(dir,'manifest.json'),manifest=readJson(manifestFile),name=path.basename(dir);
  assert.equal(manifest.schema,'whuga-campaign-manifest-v3');
  const required=['protocol.json','runs.json','summary.json','comparison.json'],missing=required.filter(n=>!exists(path.join(dir,n)));
  if(missing.length){excluded.push({path:dir,campaign:name,reason:'incomplete-campaign',missing});return null;}
  const protocolBytes=fs.readFileSync(path.join(dir,'protocol.json')),protocol=JSON.parse(protocolBytes.toString('utf8').replace(/^\uFEFF/,'')),runs=readJson(path.join(dir,'runs.json')),comparison=readJson(path.join(dir,'comparison.json'));
  assert.equal(hash(protocolBytes),manifest.protocolSha256,'Protocol mismatch');assert.equal(comparison.protocolSha256,manifest.protocolSha256);assert.equal(comparison.schema,'whuga-campaign-comparison-v3');
  assert.equal(comparison.registeredMatrixChecked,true);assert.equal(comparison.validatedRuns,runs.length);assert.equal(runs.length,protocol.runs*protocol.scenes.length*protocol.variants.length);
  const expectedKeys=new Set();for(let i=0;i<protocol.scenes.length;i++)for(let n=0;n<protocol.runs;n++)for(const v of protocol.variants)expectedKeys.add([protocol.scenes[i].name,protocol.seed+(protocol.scenes[i].seedOffset??i*1000)+n,v.name].join('/'));
  const matrixKeys=new Set(),items=[];for(const row of runs){const k=[row.scene,row.seed,row.variant].join('/');assert.ok(expectedKeys.has(k));assert.ok(!matrixKeys.has(k),'Duplicate predeclared matrix row');matrixKeys.add(k);
   const validated=comparison.runDiagnostics.find(x=>[x.scene,x.seed,x.variant].join('/')===k);assert.ok(validated);for(const field of ['shots','hits','report'])assert.equal(row[field],validated[field]);
   items.push(inspectRun(path.join(dir,row.report),{campaign:name,declaredName:protocol.name??name,category,split:protocol.split??'',scene:row.scene,seed:row.seed,variant:row.variant,baseline:protocol.variants[0].name,isBaseline:row.variant===protocol.variants[0].name},row));
  }
  assert.equal(matrixKeys.size,expectedKeys.size);const actual=items.reduce((s,i)=>s+i.round.actualShots,0);assert.equal(actual,comparison.totalEmissions);
  return{campaign:name,path:dir,category,manifestSha256:hash(fs.readFileSync(manifestFile)),protocolSha256:manifest.protocolSha256,runsSha256:hash(fs.readFileSync(path.join(dir,'runs.json'))),comparisonSha256:hash(fs.readFileSync(path.join(dir,'comparison.json'))),actualRounds:items.length,actualShots:actual,baselineRounds:items.filter(i=>i.round.isBaseline).length,baselineShots:items.filter(i=>i.round.isBaseline).reduce((s,i)=>s+i.round.actualShots,0),items};
 }
 for(const entry of fs.readdirSync(evaluation,{withFileTypes:true}).filter(e=>e.isDirectory()).sort((a,b)=>a.name.localeCompare(b.name))){
  const dir=path.join(evaluation,entry.name),manifestFile=path.join(dir,'manifest.json');if(!exists(manifestFile)){excluded.push({path:dir,reason:'no-top-level-v3-manifest'});continue;}
  try{const manifest=readJson(manifestFile);if(manifest.schema!=='whuga-campaign-manifest-v3'){excluded.push({path:dir,reason:'different-manifest-schema',schema:manifest.schema});continue;}
   const protocolFile=path.join(dir,'protocol.json'),protocol=exists(protocolFile)?readJson(protocolFile):null;
   if(/smoke|not-selection/i.test(protocol?.split??'')||/negative|tamper|replay|module/i.test(entry.name)){excluded.push({path:dir,reason:'smoke-or-non-emission-validation-not-primary'});continue;}
   const bundle=inspectCampaign(dir,'campaign');if(!bundle)continue;const{items,...meta}=bundle;found.push(meta);for(const item of items){rounds.push(item.round);fileIndex.push(item.files);shotIndex.push(...item.shotRows);}
  }catch(e){problems.push({path:dir,category:'campaign',error:e.stack});}
 }
 // Only the three known fresh smoke roots are considered. Negative/tamper
 // folders can contain copied shot files and are deliberately never traversed.
 const smokeRoots=['audit/v2-compile-check','audit/v3-smoke','audit/v3-uniform-smoke'],smokeCandidates=[],smokeRounds=[],smokeFiles=[],smokeShots=[];
 for(const relative of smokeRoots){const dir=path.join(evaluation,relative);if(!exists(dir)){smokeCandidates.push({path:dir,status:'not-found',countedInPrimary:false});continue;}
  try{let bundle;if(exists(path.join(dir,'manifest.json'))){bundle=inspectCampaign(dir,'smoke');if(!bundle){smokeCandidates.push({path:dir,status:'incomplete',countedInPrimary:false});continue;}}
   else{const reportFile=path.join(dir,'report.json');assert.ok(exists(reportFile),'Smoke needs report.json or complete V3 manifest');const report=readJson(reportFile),item=inspectRun(reportFile,{campaign:slash(relative),declaredName:slash(relative),category:'smoke',split:'smoke-not-selection',scene:report.config?.runId??'compile-smoke',seed:report.config?.seed??'',variant:'single',baseline:'single',isBaseline:true});bundle={campaign:slash(relative),path:dir,category:'smoke',actualRounds:1,actualShots:item.round.actualShots,items:[item]};}
   const{items,...meta}=bundle;smokeCandidates.push({...meta,status:'independently-counted-from-original-records',countedInPrimary:false,includeAuthorized:opts['include-smoke']===true});for(const item of items){smokeRounds.push(item.round);smokeFiles.push(item.files);smokeShots.push(...item.shotRows);}
  }catch(e){smokeCandidates.push({path:dir,status:'failed-record-verification',countedInPrimary:false,error:e.stack});problems.push({path:dir,category:'smoke',error:e.stack});}
 }
 const roundFields=['category','campaign','split','scene','seed','variant','baseline','isBaseline','actualShots','hits','misses','hitRate','clock','geometryMode','noisePixels','role','distance','motion','shooterMotion','inputRequests','algorithmResults','truthRecords','eligibleRatio','errors','workerSha256','controllerSha256','declaredTrajectorySha256','reportRelativeToEvaluation','reportSha256','reportPath'];
 const indexFields=['category','campaign','scene','seed','variant','actualShots','hits','runKey','reportPath','reportSha256',...['shots','frames','scorerTruth'].flatMap(k=>[k+'Path',k+'RelativeToEvaluation',k+'Sha256',k+'Bytes',k+'Lines'])];
 const shotFields=['category','campaign','scene','seed','variant','shotId','shotTime','hit','hitTime','shotsRelativeToEvaluation','shotsSha256','line','runKey'];
 csv(path.join(out,'rounds.csv'),roundFields,rounds);writeJson(path.join(out,'rounds.json'),rounds);
 csv(path.join(out,'shot-files-index.csv'),indexFields,fileIndex);writeJson(path.join(out,'shot-files-index.json'),fileIndex);
 csv(path.join(out,'shot-record-index.csv'),shotFields,shotIndex);writeJson(path.join(out,'shot-record-index.json'),shotIndex);
 writeJson(path.join(out,'smoke-candidates.json'),smokeCandidates);csv(path.join(out,'smoke-rounds.csv'),roundFields,smokeRounds);writeJson(path.join(out,'smoke-rounds.json'),smokeRounds);
 csv(path.join(out,'smoke-shot-files-index.csv'),indexFields,smokeFiles);writeJson(path.join(out,'smoke-shot-files-index.json'),smokeFiles);csv(path.join(out,'smoke-shot-record-index.csv'),shotFields,smokeShots);writeJson(path.join(out,'smoke-shot-record-index.json'),smokeShots);
 const primaryShots=rounds.reduce((s,r)=>s+r.actualShots,0),smokeCount=smokeRounds.reduce((s,r)=>s+r.actualShots,0),includedSmoke=opts['include-smoke']===true;
 assert.equal(shotIndex.length,primaryShots);assert.equal(smokeShots.length,smokeCount);
 const result={schema:'whuga-total-aim-evidence-v1',indexedAt:new Date().toISOString(),evaluation,newProjectileEmissionsByThisIndexer:0,
  primary:{campaigns:found.length,rounds:rounds.length,actualShots:primaryShots,baselineRounds:rounds.filter(r=>r.isBaseline).length,baselineShots:rounds.filter(r=>r.isBaseline).reduce((s,r)=>s+r.actualShots,0)},
  smoke:{candidateRoots:smokeRoots,independentlyVerifiedRounds:smokeRounds.length,independentlyVerifiedShots:smokeCount,includedInArchiveTotal:includedSmoke,expected19IsNotUsedAsCountingInput:true},
  archiveTotalShots:primaryShots+(includedSmoke?smokeCount:0),allRequiredRecordsVerified:problems.length===0,problems,protectedVerificationPassed:protectedResult.overallPassed,
  campaigns:found,excluded,sourceScriptSha256:hash(fs.readFileSync(__filename)),
  accounting:['Each original run is read exactly once from runs.json, not once per baseline/candidate comparison.','Different campaign/seed/run records remain separate even if their bytes or outcomes happen to match.','Negative/tamper copies and module replays are never traversed as emission roots.','Smoke is independently inspected and listed separately; --include-smoke only adds verified originals to the archive total.','The indexer emits zero projectiles; all counts refer to earlier original experiments.','frames/scorer-truth hashes and line counts index evidence; the existing V3 validator and input audit remain responsible for full input/timing/source-contract validation.','Source protection and the historical byte-prefix verification are separate outputs and do not change shot accounting.']};
 writeJson(path.join(out,'evidence-summary.json'),result);
 const lines=['本轮证据索引（只读既有实验；本索引程序新增发弹0）',`已完成顶层 V3 campaign：${found.length} 批、${rounds.length} 轮、${primaryShots} 发。`,
  `其中基线只计 ${result.primary.baselineRounds} 轮、${result.primary.baselineShots} 发；没有因同一基线被多个候选对照而重复计数。`,
  `独立读取 smoke 原始记录：${smokeRounds.length} 轮、${smokeCount} 发；${includedSmoke?'已按 --include-smoke 加入档案总数':'单列，尚未加入档案总数'}。`,
  `档案总数：${result.archiveTotalShots} 发。19不是程序的输入或硬编码结果，smoke应以文件核验结果为准。`,
  `记录问题数：${problems.length}；保护文件与历史前缀核验：${protectedResult.overallPassed?'通过':'未通过/未能完成，请读单独报告'}。`,
  'rounds.csv/json：每个原始轮次只一行。shot-files-index.csv/json：逐发、逐帧、评分真值文件的路径/SHA/条数。',
  'shot-record-index.csv/json：每发对应的原始文件、行号、shotId、时刻和命中结果。以原JSONL为证据，不回写实验记录。',
  'smoke-*：对应的独立 smoke 索引。smoke-candidates.json：发现与独立核验情况。',
  'protected-source-verification.* 与保护文件与历史核验.txt：579个保护文件及旧历史字节前缀的独立检查。',
  '不同批次没有合并为新实验。negative/tamper拷贝和模块重放不属于新增发弹。',
  problems.length?'存在记录缺失/不一致，汇总是部分结果，不能宣称全部完成。':'本次发现的所需原始记录计数一致。'];fs.writeFileSync(path.join(out,'证据索引说明.txt'),lines.join('\r\n')+'\r\n');
 console.log(JSON.stringify({out,primaryCampaigns:found.length,primaryRounds:rounds.length,primaryShots,smokeRounds:smokeRounds.length,smokeShots:smokeCount,includeSmoke:includedSmoke,archiveTotalShots:result.archiveTotalShots,problems:problems.length,protectedPassed:protectedResult.overallPassed,newProjectileEmissions:0}));
 if(problems.length||!protectedResult.overallPassed)process.exitCode=2;return result;
}
module.exports={inspectJsonLines,verifyProtected};if(require.main===module)main(process.argv.slice(2));
