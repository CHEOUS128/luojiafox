'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const suite=path.resolve(process.argv[2]||'开发记录/自瞄研究_20261202/screen-intercept-fixed-v2');
const all=JSON.parse(fs.readFileSync(path.join(suite,'runs.json'))),protocol=JSON.parse(fs.readFileSync(path.join(suite,'protocol.json')));
const baseline=protocol.variants[0],candidate=protocol.variants[1];assert.ok(candidate,'two variants required');
let seed=20261202;const random=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296;};
const scenes=[...new Set(all.map(j=>j.scene))];
const same=['clock','shots','seed','motion','shooterMotion','distance','role','observationTicks','transportMs','extraComputeMs','noisePixels','shuffle','split',
  'measurementPositionSigma','measurementYawSigmaDeg'];
const paired=[];
for(const a of all.filter(j=>j.variant===baseline)) {
  const b=all.find(j=>j.variant===candidate&&j.scene===a.scene&&j.seed===a.seed);assert.ok(b,'missing paired run');
  const ar=JSON.parse(fs.readFileSync(path.join(suite,a.report))),br=JSON.parse(fs.readFileSync(path.join(suite,b.report)));
  for(const field of same)assert.deepEqual(ar.config[field],br.config[field],field+' fixed');
  assert.deepEqual(ar.publicSimulationProfile,br.publicSimulationProfile);assert.deepEqual(ar.sourceHashes,br.sourceHashes);
  assert.equal(ar.workerSha256,br.workerSha256);
  const read=r=>fs.readFileSync(r.files.shots,'utf8').trim().split(/\r?\n/).map(JSON.parse);
  const aa=read(ar),bb=read(br);assert.equal(aa.length,bb.length);
  for(let i=0;i<aa.length;i++)assert.equal(aa[i].shotTime,bb[i].shotTime,'uniform emission time');
  paired.push({scene:a.scene,seed:a.seed,shots:a.shots,beforeHits:a.hits,afterHits:b.hits,
    beforeErrors:ar.workerErrors,afterErrors:br.workerErrors,difference:b.hitRate-a.hitRate});
}
assert.equal(paired.length*2,all.length,'no missing/excess variant runs');
const strata=scenes.map(name=>paired.filter(r=>r.scene===name));
function interval(groups) {
  const draws=[];for(let i=0;i<20000;i++){let sum=0;for(const group of groups){let difference=0;
    for(let n=0;n<group.length;n++)difference+=group[Math.floor(random()*group.length)].difference;
    sum+=difference/group.length;}draws.push(sum/groups.length);}
  draws.sort((a,b)=>a-b);return [draws[500],draws[19500]];
}
const totals=strata.map((group,i)=>{const n=group.reduce((s,r)=>s+r.shots,0),a=group.reduce((s,r)=>s+r.beforeHits,0),b=group.reduce((s,r)=>s+r.afterHits,0);
  return {scene:scenes[i],runs:group.length,shotsPerVariant:n,beforeHits:a,afterHits:b,beforeRate:a/n,afterRate:b/n,
    difference:(b-a)/n,bootstrap95:interval([group]),beforeWorkerErrors:group.reduce((s,r)=>s+r.beforeErrors,0),afterWorkerErrors:group.reduce((s,r)=>s+r.afterErrors,0)};});
const result={schema:'whuga-causal-comparison-v1',baseline,candidate,protocol,totals,pairedRuns:paired,bootstrap95:interval(strata),
  meanDifference:totals.reduce((s,r)=>s+r.difference,0)/totals.length,bootstrapReplicates:20000,
  unit:'whole paired seed/run within scenario, then equal scenario average; exploratory screen, not confirmatory',
  promotion:false,limitations:['ideal corner tier','screen seeds only','no original whole-entry or RGB acceptance']};
fs.writeFileSync(path.join(suite,'comparison.json'),JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify({totals,meanDifference:result.meanDifference,bootstrap95:result.bootstrap95}));
