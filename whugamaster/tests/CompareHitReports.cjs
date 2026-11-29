'use strict';
// Paired whole-run bootstrap preserves within-trajectory shot dependence.
const fs=require('node:fs'),assert=require('node:assert/strict');
const [beforeFile,afterFile,outputFile]=process.argv.slice(2);
const physicsRuleComparison=process.argv.includes('--physics-rule-comparison');
if(!beforeFile||!afterFile)throw Error('Usage: node tests/CompareHitReports.cjs before.jsonl after.jsonl [report.json]');
const read=file=>fs.readFileSync(file,'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const before=read(beforeFile),after=read(afterFile),condition=r=>JSON.stringify([r.scene,r.shooterMotion||'stationary',r.distance,r.targetRole,r.delayTicks]),key=r=>`${condition(r)}/${r.seed}/${r.shotTime}`;
const old=new Map(before.map(r=>[key(r),r]));assert.equal(old.size,before.length,'unique before emissions');
const runs=new Map(),paired={bothHit:0,beforeOnlyHit:0,afterOnlyHit:0,bothMiss:0};
for(const row of after){const previous=old.get(key(row));assert.ok(previous,'same seed and true emission time');
  const fields=['scene','shooterMotion','inputContract','distance','targetRole','projectileSpeed','gravity','observationTicks','delayTicks','runTrajectorySha256'];
  fields.push(...(physicsRuleComparison?['yaw','pitch']:['inheritMotion','projectileRule']));
  for(const field of fields)assert.deepEqual(previous[field],row[field],field+' is held fixed');
  if(physicsRuleComparison){assert.equal(previous.projectileRule,'world-fixed-no-motion');assert.equal(row.projectileRule,'muzzle-relative-with-motion');}
  const name=condition(row)+'/'+row.seed;if(!runs.has(name))runs.set(name,{seed:row.seed,condition:condition(row),shots:0,beforeHits:0,afterHits:0});
  const run=runs.get(name);run.shots++;run.beforeHits+=+previous.hit;run.afterHits+=+row.hit;
  paired[previous.hit?(row.hit?'bothHit':'beforeOnlyHit'):(row.hit?'afterOnlyHit':'bothMiss')]++;
  old.delete(key(row));
}
assert.equal(old.size,0,'same actual number of emitted shots');
const groups=[...runs.values()].map(r=>({...r,difference:r.afterHits/r.shots-r.beforeHits/r.shots}));
let rng=20261129;const random=()=>{rng=(Math.imul(rng,1664525)+1013904223)>>>0;return rng/4294967296;};
const strata=new Map();for(const group of groups){if(!strata.has(group.condition))strata.set(group.condition,[]);strata.get(group.condition).push(group);}
function interval(parts){const samples=[];for(let n=0;n<20000;n++){let hitsA=0,hitsB=0,shots=0;for(const stratum of parts)for(let k=0;k<stratum.length;k++){const r=stratum[Math.floor(random()*stratum.length)];hitsA+=r.beforeHits;hitsB+=r.afterHits;shots+=r.shots;}samples.push((hitsB-hitsA)/shots);}samples.sort((a,b)=>a-b);return [samples[500],samples[19500]];}
const overallInterval=interval([...strata.values()]);
const conditions=[...strata].map(([name,part])=>{const shots=part.reduce((n,r)=>n+r.shots,0),beforeHits=part.reduce((n,r)=>n+r.beforeHits,0),afterHits=part.reduce((n,r)=>n+r.afterHits,0);return {condition:JSON.parse(name),runs:part.length,shots,beforeHits,afterHits,beforeRate:beforeHits/shots,afterRate:afterHits/shots,difference:(afterHits-beforeHits)/shots,bootstrap95:interval([part])};});
const beforeHits=before.filter(r=>r.hit).length,afterHits=after.filter(r=>r.hit).length;
const result={schema:'whuga-paired-hit-comparison-v1',shots:before.length,beforeHits,afterHits,beforeRate:beforeHits/before.length,afterRate:afterHits/after.length,
  difference:(afterHits-beforeHits)/before.length,bootstrap95:overallInterval,bootstrapUnit:'paired entire seed/run resampled within each fixed condition; no independently resampled adjacent shots',bootstrapReplicates:20000,
  paired,conditions,runs:groups,comparisonKind:physicsRuleComparison?'public-projectile-physics-rule':'game-controller',
  reusesExistingShots:physicsRuleComparison,
  interpretation:physicsRuleComparison?'same emission axes/times, scripted trajectory hashes and original-input worker; only public projectile inheritance rule differs. Reuses the baseline shots from two completed 10000-shot suites, not additional emissions or a pure algorithm improvement.':'same true shot times, scripted driver and target trajectory hashes, seeds and physics; game controller comparison under frozen original-input worker; not an official UA full-system acceptance'};
if(outputFile)fs.writeFileSync(outputFile,JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify(result));
