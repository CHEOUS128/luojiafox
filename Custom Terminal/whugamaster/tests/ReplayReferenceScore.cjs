'use strict';
// Recompute display references from existing shot records. No game/worker/training.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),crypto=require('node:crypto'),assert=require('node:assert/strict');
const root=path.resolve(__dirname,'..');
const option=(name,fallback)=>process.argv.find(s=>s.startsWith('--'+name+'='))?.slice(name.length+3)??fallback;
const out=path.resolve(option('out',path.join(root,'开发记录','命中参考_20261129','offline-reference')));
const frozenQuality=path.join(out,'source','aim-quality.js');
const qualityFile=path.resolve(option('quality',fs.existsSync(frozenQuality)?frozenQuality:path.join(root,'web','aim-quality.js')));
const quality=require(qualityFile),sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const qualityBytes=fs.readFileSync(qualityFile),qualityHash=sha(qualityBytes);
assert.equal(qualityHash,'ddf3ee6a7812090d4879e07c7fa3ea3a425699bcdb24d5570451d38e42629833','Reviewed reference function is frozen');
const scoreKind='aim-reference-v1';
const old=path.join(root,'开发记录','里程碑02_实验数据');
const datasets=[
 {id:'main-10000',folder:'04_原输入_继承规则_20000发',file:'baseline.jsonl.gz',expected:10000,role:'Existing final main shots; baseline only, not doubled with identical candidate'},
 ...['train','validation','test'].map(split=>({id:'calibration-'+split,folder:'05_继承规则校准_14700发',file:split+'.jsonl.gz',expected:split==='train'?6300:4200,role:'Existing independent '+split+' records; no fitting or parameter selection in this replay'}))
];
fs.mkdirSync(path.join(out,'source'),{recursive:true});fs.writeFileSync(path.join(out,'source','aim-quality.js'),qualityBytes);
const rows=[],sources=[],checks={independentFormulaRows:0,maxFormulaDifference:0,onlineOfflineEquivalenceCases:0,inputMutations:0};
const featureNames=quality.featureNames;
assert.equal(featureNames.length,8);
function independent(f,future){const e=Math.max(0,Math.hypot(f[1],f[2])-.05)/.95,m=f[6],phi=Math.abs(f[7])*future;return {score:1/(1+.5*e*e+.02*m*m+.4*phi*phi),e,m,phi};}
for(let i=0;i<101;i++){
 const f=[12,i/80,i/200,.015,0,0,i/20,2.1],extra=i/1000,future=.2+f[3],offline=f.slice();offline[3]+=extra;
 const a=quality.referenceScore(f,future,extra),b=quality.referenceScore(offline,future+extra,0);
 assert.equal(a.scoreKind,scoreKind);assert.ok(Math.abs(a.referenceScore-b.referenceScore)<1e-12);
 assert.ok(Math.abs(a.referenceComponents.phi-b.referenceComponents.phi)<1e-12);checks.onlineOfflineEquivalenceCases++;
}
assert.equal(quality.referenceScore([99,0,0,0,99,1,0,0],.2).referenceScore,1,'Static score ignores uncalibrated covariance');
for(const d of datasets){
 const p=path.join(old,d.folder,d.file),compressed=fs.readFileSync(p),raw=zlib.gunzipSync(compressed),lines=raw.toString('utf8').replace(/^\uFEFF/,'').split(/\r?\n/).filter(Boolean);
 assert.equal(lines.length,d.expected);
 sources.push({...d,source:path.relative(out,p).replaceAll('\\','/'),compressedSha256:sha(compressed),uncompressedSha256:sha(raw),rawRows:lines.length});
 for(let i=0;i<lines.length;i++){
  const r=JSON.parse(lines[i]),q=r.quality||{},f=q.features,o=r.output||{};
  let result={referenceScore:null,scoreKind,referenceComponents:null,referenceReason:'original_quality_'+(q.reason||'invalid')},future=null;
  if(q.valid===true){
   if(!Number.isFinite(o.flightTime)||o.flightTime<0)result.referenceReason='missing_or_invalid_flight_time';
   else if(!Array.isArray(f)||f.length!==8)result.referenceReason='invalid_saved_features';
   else{
    future=o.flightTime+f[3];const before=JSON.stringify(f);
    result=quality.referenceScore(f,future,0);
    if(JSON.stringify(f)!==before)checks.inputMutations++;
    if(result.referenceScore!==null){
     const expected=independent(f,future),delta=Math.abs(expected.score-result.referenceScore);
     assert.ok(delta<1e-12,'Documented math equals exported online function');
     for(const k of ['e','m','phi'])assert.ok(Math.abs(expected[k]-result.referenceComponents[k])<1e-12);
     checks.independentFormulaRows++;checks.maxFormulaDifference=Math.max(checks.maxFormulaDifference,delta);
    }
   }
  }
  const components=result.referenceComponents||{};
  rows.push({dataset:d.id,sourceRow:i+1,sourceRowSha256:sha(lines[i]),runId:r.runId,seed:r.seed,shotId:r.shotId,shotTime:r.shotTime,resolveTime:r.resolveTime,
   scene:r.scene,shooterMotion:r.shooterMotion||'stationary',distance:r.distance,targetRole:r.targetRole,split:r.split,hit:r.hit===true,hitReason:r.reason,
   projectileRule:r.projectileRule,originalQualityValid:q.valid===true,originalQualityReason:q.reason||null,
   recordedProbabilityPresent:Object.hasOwn(q,'probability'),recordedProbability:Object.hasOwn(q,'probability')?q.probability:null,
   rawReferenceScore:result.referenceScore,referencePercent:result.referenceScore===null?null:result.referenceScore*100,
   scoreKind,referenceReason:result.referenceReason,referenceE:components.e??null,referenceM:components.m??null,referencePhi:components.phi??null,
   flightTime:Number.isFinite(o.flightTime)?o.flightTime:null,futureSeconds:future,features:Array.isArray(f)?f:null,
   derivation:'offline; not the value shown during the original shot',qualitySourceSha256:qualityHash});
 }
}
assert.equal(checks.inputMutations,0);assert.equal(rows.length,24700);
function percentile(values,p){if(!values.length)return null;const a=values.slice().sort((x,y)=>x-y),n=(a.length-1)*p,lo=Math.floor(n);return a[lo]+(a[Math.ceil(n)]-a[lo])*(n-lo);}
const mean=a=>a.length?a.reduce((s,v)=>s+v,0)/a.length:null;
function stats(rs){
 const valid=rs.filter(r=>r.rawReferenceScore!==null),p=valid.map(r=>r.rawReferenceScore),unknown=rs.filter(r=>r.rawReferenceScore===null),reasons={};
 for(const r of unknown)reasons[r.referenceReason]=(reasons[r.referenceReason]||0)+1;
 return {shots:rs.length,hits:rs.filter(r=>r.hit).length,actualHitRate:mean(rs.map(r=>Number(r.hit))),validReferenceRows:valid.length,unknownReferenceRows:unknown.length,
  validReferenceHits:valid.filter(r=>r.hit).length,actualHitRateAmongValid:mean(valid.map(r=>Number(r.hit))),
  meanReference:mean(p),medianReference:percentile(p,.5),p10Reference:percentile(p,.1),p90Reference:percentile(p,.9),
  middleFiveToNinetyFiveFraction:mean(p.map(v=>Number(v>.05&&v<.95))),roundedDisplayEndpointFraction:mean(p.map(v=>Number(Math.round(v*100)===0||Math.round(v*100)===100))),unknownReasons:reasons};
}
function grouped(keys){
 const groups=new Map();for(const r of rows){const k=JSON.stringify(keys.map(n=>r[n]));if(!groups.has(k))groups.set(k,[]);groups.get(k).push(r);}
 return [...groups.values()].map(rs=>({...Object.fromEntries(keys.map(k=>[k,rs[0][k]])),...stats(rs)}));
}
const conditions=grouped(['dataset','scene','shooterMotion','distance','targetRole']),motions=grouped(['dataset','scene','shooterMotion']);
const summary={schema:'whuga-offline-reference-replay-v1',date:'2026-11-29',scoreKind,qualitySourceSha256:qualityHash,
 formula:'e=max(0,hypot(aimYawNorm,aimPitchNorm)-0.05)/0.95; m=speedFlightNorm; phi=abs(turnRateAbs)*(flightTime+saved observationAge); reference=1/(1+0.5*e^2+0.02*m^2+0.4*phi^2)',
 semantics:'Offline derived display reference. Not calibrated probability, not an original online display, not new hit-rate evidence. No smoothing reconstructed from 2Hz shot samples.',
 accounting:{replayedExistingRows:rows.length,newProjectilesEmitted:0,trainingRuns:0,originalRecordedProbabilityChanges:0,mainShotsReused:10000,existingCalibrationShotsReused:14700},
 checks,datasets:datasets.map(d=>({id:d.id,...stats(rows.filter(r=>r.dataset===d.id))})),sources,
 denominators:'actualHitRate includes every original emitted row. Reference means/quantiles and actualHitRateAmongValid use only rows with a defined new reference; unknown rows and original reasons remain in all outputs.',
 timeEquivalence:'Online futureSeconds=original flight+original age, plus extra display age once. Offline saved features already include total age, so call referenceScore(saved features, flightTime+saved features[3], 0).',
 originalInputBoundary:'Only the eight already evaluated legal features and original Planner flight time enter referenceScore; scene, own motion label and actual hit are offline grouping/evaluation fields.',
 limitations:['Raw score only; 2Hz shot records cannot reconstruct the real continuous HUD smoothing or actual rendered camera comfort.',
 'Fixed global coefficients were selected for a continuous display reference; group means are not required to match actual hit rates.',
 'Missing or stale original observations remain unknown. No historical probability fields are filled retroactively.']};
function writeJson(name,value){fs.writeFileSync(path.join(out,name),JSON.stringify(value,null,2)+'\n');}
function csv(name,rs,columns){const enc=v=>{if(v===null||v===undefined)return '';const s=typeof v==='object'?JSON.stringify(v):String(v);return /[",\n\r]/.test(s)?'"'+s.replaceAll('"','""')+'"':s;};fs.writeFileSync(path.join(out,name),'\uFEFF'+columns.join(',')+'\n'+rs.map(r=>columns.map(c=>enc(r[c])).join(',')).join('\n')+'\n');}
const columns=['dataset','sourceRow','runId','seed','shotId','shotTime','resolveTime','scene','shooterMotion','distance','targetRole','split','hit','hitReason','projectileRule','originalQualityValid','originalQualityReason','recordedProbabilityPresent','recordedProbability','rawReferenceScore','referencePercent','scoreKind','referenceReason','referenceE','referenceM','referencePhi','flightTime','futureSeconds','features','sourceRowSha256','qualitySourceSha256','derivation'];
csv('reference-shots.csv',rows,columns);csv('reference-motion-summary.csv',motions,Object.keys(motions[0]));csv('reference-conditions.csv',conditions,Object.keys(conditions[0]));
fs.writeFileSync(path.join(out,'reference-shots.jsonl.gz'),zlib.gzipSync(Buffer.from(rows.map(r=>JSON.stringify(r)).join('\n')+'\n'),{level:9,mtime:0}));
writeJson('summary.json',summary);writeJson('motion-summary.json',motions);writeJson('condition-summary.json',conditions);
const viewColumns=['dataset','runId','seed','shotId','shotTime','scene','shooterMotion','distance','targetRole','hit','recordedProbability','rawReferenceScore','referencePercent','referenceE','referenceM','referencePhi','referenceReason'];
const viewerData={summary,motions,conditions,columns:viewColumns,values:rows.map(r=>viewColumns.map(k=>r[k]))};
const viewer=fs.readFileSync(path.join(__dirname,'reference-score-viewer.html'),'utf8').replace('__REFERENCE_DATA__',JSON.stringify(viewerData).replaceAll('<','\\u003c'));
fs.writeFileSync(path.join(out,'逐发参考曲线.html'),viewer);
const outputs=['reference-shots.csv','reference-motion-summary.csv','reference-conditions.csv','reference-shots.jsonl.gz','summary.json','motion-summary.json','condition-summary.json','逐发参考曲线.html','source/aim-quality.js'];
writeJson('manifest.json',{schema:'whuga-offline-derived-files-v1',scoreKind,rawSourcesUnchanged:true,newProjectilesEmitted:0,sources,files:outputs.map(file=>{const b=fs.readFileSync(path.join(out,file));return {file,bytes:b.length,sha256:sha(b)};}),generator:{file:path.relative(out,__filename).replaceAll('\\','/'),sha256:sha(fs.readFileSync(__filename))},template:{file:path.relative(out,path.join(__dirname,'reference-score-viewer.html')).replaceAll('\\','/'),sha256:sha(fs.readFileSync(path.join(__dirname,'reference-score-viewer.html')))}});
console.log(JSON.stringify({out,accounting:summary.accounting,checks,datasets:summary.datasets},null,2));
