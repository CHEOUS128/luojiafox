'use strict';
// Archive existing files only. Never launches the game, worker or projectile tests.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto'),zlib=require('node:zlib'),cp=require('node:child_process'),assert=require('node:assert/strict');
const root=path.resolve(__dirname,'..'),repo=path.resolve(root,'..');
const option=(name,fallback)=>process.argv.find(s=>s.startsWith('--'+name+'='))?.slice(name.length+3)??fallback;
const stage=option('stage','C:/Users/CH/Documents/ChatGPT/robomaster自定义客户端开发/whuga-hit-stage-20261129');
const out=path.resolve(option('out',path.join(root,'开发记录','命中参考_20261129','historical-ablation-1200')));
const previous=path.join(root,'开发记录','里程碑02_实验数据'),sha=b=>crypto.createHash('sha256').update(b).digest('hex');
fs.mkdirSync(path.join(out,'original'),{recursive:true});fs.mkdirSync(path.join(out,'source'),{recursive:true});
const variants=[
  {id:'old-control-gate-off',stem:'validation-base-old-400',controller:'16d2808e9329941f47b93006769aa829b9dc07a3068764c00ef1d907a10bd6d1',gate:false},
  {id:'midpoint-control-gate-off',stem:'validation-base-new-400',controller:'30d9918160a070603ecb3c02232aeb900eff90d5bef531e770a78939dd827adb',gate:false},
  {id:'midpoint-control-gate-on',stem:'validation-gate-new-400',controller:'30d9918160a070603ecb3c02232aeb900eff90d5bef531e770a78939dd827adb',gate:true}
];
const files=[],all=[];
function save(relative,bytes,source){const p=path.join(out,relative);fs.writeFileSync(p,bytes);files.push({file:relative.replaceAll('\\','/'),bytes:bytes.length,sha256:sha(bytes),source});return bytes;}
function readRows(p){const b=fs.readFileSync(p),s=(p.endsWith('.gz')?zlib.gunzipSync(b):b).toString('utf8').replace(/^\uFEFF/,'');return s.split(/\r?\n/).filter(Boolean).map(JSON.parse);}
const canonical=x=>{if(Array.isArray(x))return x.map(canonical);if(x&&typeof x==='object')return Object.fromEntries(Object.keys(x).sort().map(k=>[k,canonical(x[k])]));return x;};
const fingerprint=x=>sha(JSON.stringify(canonical(x)));
for(const v of variants){
  for(const ext of ['json','jsonl','log']){const from=path.join(stage,v.stem+'.'+ext);save('original/'+path.basename(from),fs.readFileSync(from),from);}
  v.report=JSON.parse(fs.readFileSync(path.join(stage,v.stem+'.json'),'utf8').replace(/^\uFEFF/,''));
  v.rows=readRows(path.join(stage,v.stem+'.jsonl'));assert.equal(v.rows.length,400);
  assert.equal(v.report.runs.length,4);
  for(const r of v.report.runs){assert.equal(r.motionGate,v.gate);assert.equal(r.controllerSha256,v.controller);assert.equal(r.tracking,'baseline');assert.equal(r.split,'validation');assert.equal(r.scheduledShots,100);assert.equal(r.actualEmitted,100);}
  for(const row of v.rows)all.push({variant:v.id,row});
}
const expected={'tests/HitBenchmarkProcess.cs':'91ccfdb7e90fefee417b99054c9fa82aa6f91bdfc068e7eb73d2b090fdf9a6c3','src/Game.cs':'396fffc1e253fedfaf8756a44cfd3305a51364a117a7664b4d38d8240258e855'};
for(const [name,hash]of Object.entries(expected)){
  const bytes=cp.execFileSync('git',['show','d3cb606:whugamaster/'+name],{cwd:repo,maxBuffer:8*1024*1024});assert.equal(sha(bytes),hash);save('source/'+path.basename(name),bytes,'Git d3cb606 exact blob; matches report '+(name.startsWith('src/')?'fixtureSourceSha256':'driverSourceSha256'));
}
save('source/HitRateBenchmark.cjs',cp.execFileSync('git',['show','d3cb606:whugamaster/tests/HitRateBenchmark.cjs'],{cwd:repo,maxBuffer:8*1024*1024}),'Git d3cb606 exact blob; collection script was not fingerprinted separately in original reports');
const oldController=fs.readFileSync(path.join(stage,'baseline','whugamaster','web','aim-control.js'));assert.equal(sha(oldController),variants[0].controller);
save('source/aim-control-before.cjs',oldController,'Original frozen stage baseline');
const midpoint=cp.execFileSync('git',['show','d3cb606:whugamaster/web/aim-control.js'],{cwd:repo});assert.equal(sha(midpoint),variants[1].controller);
save('source/aim-control-midpoint.cjs',midpoint,'Git d3cb606 exact blob');
// Diagnostic shadow shots consume internal IDs differently. Pair actual shots
// by the preserved seed and actual scheduled emission time, not internal ID.
const key=r=>r.seed+'|'+r.shotTime.toFixed(9);
function pair(a,b){
  const right=new Map(b.rows.map(r=>[key(r),r]));assert.equal(right.size,b.rows.length);
  const counts={bothHit:0,beforeOnlyHit:0,afterOnlyHit:0,bothMiss:0};const runs=[];
  for(const x of a.rows){const y=right.get(key(x));assert.ok(y);
    for(const k of ['scene','seed','distance','targetRole','projectileSpeed','gravity','observationTicks','shotTime'])assert.equal(y[k],x[k],k);
    counts[x.hit?(y.hit?'bothHit':'beforeOnlyHit'):(y.hit?'afterOnlyHit':'bothMiss')]++;
  }
  for(const seed of [620,621,622,623])runs.push({seed,shots:100,beforeHits:a.rows.filter(r=>r.seed===seed&&r.hit).length,afterHits:b.rows.filter(r=>r.seed===seed&&r.hit).length});
  for(let i=0;i<4;i++){const x=a.report.runs[i],y=b.report.runs[i];for(const k of ['workerSha256','fixtureSourceSha256','driverSourceSha256','seed','scene','distance','uniformFrequencyHz','observationTicks'])assert.deepEqual(y[k],x[k],k);}
  return {before:a.id,after:b.id,pairKey:'seed + actual shotTime (not internal shotId)',shots:400,beforeHits:a.report.hits,afterHits:b.report.hits,differencePercentagePoints:Number((100*(b.report.hitRate-a.report.hitRate)).toFixed(10)),paired:counts,runs};
}
const pairings=[pair(variants[0],variants[1]),pair(variants[1],variants[2])];
// Read the old archive without unpacking it. Python uses only the standard library.
const python=option('python',null);assert.ok(python,'Pass the bundled Python path for read-only ZIP inspection');
const zipRead="import zipfile,json,sys\nwith zipfile.ZipFile(sys.argv[1]) as z:\n print(json.dumps([json.loads(line) for n in z.namelist() if n.startswith('raw/') and n.endswith('.jsonl') for line in z.read(n).decode('utf-8-sig').splitlines() if line]))";
const zipped=JSON.parse(cp.execFileSync(python,['-c',zipRead,path.join(previous,'历史实验.zip')],{maxBuffer:128*1024*1024}).toString('utf8'));
const priorSets=[{id:'historical-16000',rows:zipped}];
for(const [folder,parts]of [
 ['02_原输入_旧弹丸规则_20000发',['baseline','candidate']],
 ['03_原规则校准_14700发',['train','validation','test']],
 ['04_原输入_继承规则_20000发',['baseline','candidate']],
 ['05_继承规则校准_14700发',['train','validation','test']]
])for(const part of parts)priorSets.push({id:folder+'/'+part,rows:readRows(path.join(previous,folder,part+'.jsonl.gz'))});
const exploratory=JSON.parse(fs.readFileSync(path.join(previous,'07_探索与失败试验','summary.json'),'utf8').replace(/^\uFEFF/,''));
for(const e of exploratory.experiments)priorSets.push({id:'exploratory/'+e.experiment,rows:readRows(path.join(previous,'07_探索与失败试验',e.file))});
const prior=new Map();let priorRows=0;for(const s of priorSets)for(const r of s.rows){priorRows++;const h=fingerprint(r);if(!prior.has(h))prior.set(h,s.id);}
assert.equal(priorRows,88540);
const duplicateRows=[];const own=new Set();for(const {variant,row}of all){const h=fingerprint(row);assert.ok(!own.has(h),'Ablation raw duplicate');own.add(h);if(prior.has(h))duplicateRows.push({variant,seed:row.seed,shotId:row.shotId,priorDataset:prior.get(h)});}
const summary={schema:'whuga-historical-ablation-archive-v1',date:'2026-11-29',kind:'existing historical evidence newly archived; no new projectile emission',
  inputBoundary:'Historical engine-self-position adapter, not the current original-input-only system',
  conditions:{scene:'fullspeed-reversal',distance:5,targetRole:3,speed:22,gravity:9.7833,seeds:[620,621,622,623],split:'validation',uniformFrequencyHz:2,observationTicks:4},
  variants:variants.map(v=>({id:v.id,rows:v.rows.length,hits:v.report.hits,hitRate:v.report.hitRate,motionGate:v.gate,controllerSha256:v.controller,workerSha256:v.report.runs[0].workerSha256,raw:'original/'+v.stem+'.jsonl',report:'original/'+v.stem+'.json'})),
  pairings,accounting:{existingMilestoneRowsChecked:priorRows,existingMilestoneDistinctFullRecordHashes:prior.size,newlyArchivedHistoricalRows:all.length,overlapFullRecordHashes:duplicateRows.length,uniqueAdditionalHistoricalRows:all.length-duplicateRows.length,newProjectilesEmitted:0,previous88540Unchanged:true},
  duplicateRows,limitations:['These validation seeds are separate from formal seeds 4001–4010. The increments cannot partition the formal 309-to-408 gain.',
    'Exact full-record canonical JSON hashes are compared against all 88540 previously archived records. Identical outcomes with different controller/observation records are separate existing experiments.',
    'Reports fingerprint the B41 worker. Source snapshots cover verified driver, scoring fixture and controllers, not a complete byte-for-byte source snapshot of that older worker.']};
save('summary.json',Buffer.from(JSON.stringify(summary,null,2)+'\n'),'Derived from original archived reports and rows');
fs.writeFileSync(path.join(out,'manifest.json'),JSON.stringify({schema:'whuga-archive-files-v1',files,summary:'summary.json',rawBytesPreserved:true,newProjectilesEmitted:0},null,2)+'\n');
console.log(JSON.stringify({out,variants:summary.variants,pairings,accounting:summary.accounting},null,2));
