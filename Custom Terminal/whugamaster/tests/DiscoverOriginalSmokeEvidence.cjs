'use strict';
// Small bounded discovery: inspect only three original smoke roots, never
// negative copies, module replay trees or large live campaign directories.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto'),assert=require('node:assert/strict');
const evaluation=path.join(__dirname,'../开发记录/自瞄总评_20261202'),read=f=>JSON.parse(fs.readFileSync(f,'utf8')),sha=x=>crypto.createHash('sha256').update(x).digest('hex');
const roots=['audit/v2-compile-check','audit/v3-smoke','audit/v3-uniform-smoke'],found=[];
for(const name of roots){const dir=path.join(evaluation,name),runsFile=path.join(dir,'runs.json');assert.ok(fs.existsSync(dir),'Original smoke root missing');const rows=fs.existsSync(runsFile)?read(runsFile):[{report:'report.json'}],runs=[];
 for(const row of rows){const file=path.join(dir,row.report),report=read(file),shotFile=path.join(path.dirname(file),'shots.jsonl'),bytes=fs.readFileSync(shotFile),shots=bytes.toString('utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);assert.equal(new Set(shots.map(s=>s.shotId)).size,shots.length);assert.equal(report.actualEmitted,shots.length);assert.equal(report.hits,shots.filter(s=>s.hit).length);if(row.shots!==undefined)assert.equal(row.shots,shots.length);
  runs.push({report:file,shotsPath:shotFile,shotsSha256:sha(bytes),shots:shots.length,hits:shots.filter(s=>s.hit).length});}
 found.push({root:name,rounds:runs.length,shots:runs.reduce((s,r)=>s+r.shots,0),runs});
}
const result={schema:'original-smoke-evidence-discovery-v1',newProjectileEmissions:0,countsReadFromRecords:true,roots:found,totalRounds:found.reduce((s,r)=>s+r.rounds,0),totalOriginalShots:found.reduce((s,r)=>s+r.shots,0),excluded:'negative/tamper copies and module replays are not read; this discovery never emits a projectile'};
fs.writeFileSync(path.join(evaluation,'audit/smoke-independent-count.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify({roots:found.map(({runs,...r})=>r),totalOriginalShots:result.totalOriginalShots,newProjectileEmissions:0}));
