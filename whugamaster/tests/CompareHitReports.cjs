'use strict';
// Paired whole-run bootstrap preserves within-trajectory shot dependence.
const fs=require('node:fs'),assert=require('node:assert/strict');
const [beforeFile,afterFile,outputFile]=process.argv.slice(2);
if(!beforeFile||!afterFile)throw Error('Usage: node tests/CompareHitReports.cjs before.jsonl after.jsonl [report.json]');
const read=file=>fs.readFileSync(file,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const before=read(beforeFile),after=read(afterFile),key=r=>`${r.seed}/${r.shotTime}`;
const old=new Map(before.map(r=>[key(r),r]));assert.equal(old.size,before.length,'unique before emissions');
const runs=new Map(),paired={bothHit:0,beforeOnlyHit:0,afterOnlyHit:0,bothMiss:0};
for(const row of after){const previous=old.get(key(row));assert.ok(previous,'same seed and true emission time');
  for(const field of ['scene','distance','targetRole','projectileSpeed','gravity','observationTicks','delayTicks'])assert.deepEqual(previous[field],row[field],field+' is held fixed');
  const name=row.seed;if(!runs.has(name))runs.set(name,{seed:name,shots:0,beforeHits:0,afterHits:0});
  const run=runs.get(name);run.shots++;run.beforeHits+=+previous.hit;run.afterHits+=+row.hit;
  paired[previous.hit?(row.hit?'bothHit':'beforeOnlyHit'):(row.hit?'afterOnlyHit':'bothMiss')]++;
  old.delete(key(row));
}
assert.equal(old.size,0,'same actual number of emitted shots');
const groups=[...runs.values()].map(r=>({...r,difference:r.afterHits/r.shots-r.beforeHits/r.shots}));
let rng=20261129;const random=()=>{rng=(Math.imul(rng,1664525)+1013904223)>>>0;return rng/4294967296;};
const samples=[];for(let n=0;n<20000;n++){let hitsA=0,hitsB=0,shots=0;for(let k=0;k<groups.length;k++){const r=groups[Math.floor(random()*groups.length)];hitsA+=r.beforeHits;hitsB+=r.afterHits;shots+=r.shots;}samples.push((hitsB-hitsA)/shots);}
samples.sort((a,b)=>a-b);const beforeHits=before.filter(r=>r.hit).length,afterHits=after.filter(r=>r.hit).length;
const result={schema:'whuga-paired-hit-comparison-v1',shots:before.length,beforeHits,afterHits,beforeRate:beforeHits/before.length,afterRate:afterHits/after.length,
  difference:(afterHits-beforeHits)/before.length,bootstrap95:[samples[500],samples[19500]],bootstrapUnit:'entire seed/run, not independently resampled adjacent shots',bootstrapReplicates:20000,
  paired,runs:groups,interpretation:'same true shot times, target seeds and physics; combined core/adapter comparison only, not an official UA full-system acceptance'};
if(outputFile)fs.writeFileSync(outputFile,JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify(result));
