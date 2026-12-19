'use strict';
// Compare a standalone C++ display formula to the game's actual JS evaluator.
// Usage: node verify_reference.cjs <repo-root> <reference_cli.exe> <output.json>
const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process'),assert=require('node:assert/strict');
const [root,exe,output]=process.argv.slice(2);
const api=require(path.resolve(root,'whugamaster/web/aim-quality.js'));
const cases=[];
for(const ex of [0,.01,.05,.1,.5,1,3])for(const m of [0,.2,2,12])for(const omega of [0,1,6])
 for(const age of [0,.05,.2,.200001]){
  const f=[0,ex,ex/2,0,0,0,m,omega],future=.23;
  cases.push({mode:'F',f,future,age,want:api.referenceScore(f,future,age).referenceScore});
 }
for(const [i,future,age] of [[3,-1,0],[3,.3,-.01],[3,.3,.01],[1,.3,0],[2,.3,0],[6,.3,0]]){
 const f=[0,0,0,0,0,0,0,0];f[i]=-.1;
 cases.push({mode:'F',f,future,age,want:api.referenceScore(f,future,age).referenceScore});
}
for(const yaw of [-3.12,-.2,0,.03,.3,3.12])for(const pitch of [-.3,0,.2])
 for(const age of [0,.07,.12,.2,.20001]){
  const f=[.2,0,0,0,0,0,1.3,2.4],future=.28;
  const geometry=[3.1,.03,.4,-.1,5,.19,.1364,yaw,pitch];
  const basis={valid:true,domain:'whugamaster-original-input-v2',inputProfile:'competition-observation-v1',
   featureNames:api.featureNames,features:f,futureSeconds:future,referenceYaw:3.1,referencePitch:.03,
   referenceYawRate:.4,referencePitchRate:-.1,distance:5,panelWidth:.19,panelHeight:.1364};
  const result=api.evaluate(basis,{yaw,pitch,ageSeconds:age,projectileRule:'muzzle-relative-with-motion'});
  cases.push({mode:'V',f,future,age,geometry,want:result.referenceScore});
 }
const input=cases.map(c=>[c.mode,...c.f,c.future,c.age,...(c.geometry||[])].join(' ')).join('\n')+'\n';
const run=cp.spawnSync(path.resolve(exe),[],{input,encoding:'utf8'});
assert.equal(run.status,0,run.stderr);
const lines=run.stdout.trim().split(/\r?\n/);assert.equal(lines.length,cases.length);
let valid=0,unknown=0,maxAbsoluteError=0;
for(let i=0;i<cases.length;i++){
 const actual=lines[i]==='null'?null:Number(lines[i].split(' ')[0]);
 if(cases[i].want===null){assert.equal(actual,null,`case ${i}`);unknown++;}
 else {assert(actual!==null&&Number.isFinite(actual));const error=Math.abs(actual-cases[i].want);
  assert(error<1e-12,`case ${i}: ${actual} != ${cases[i].want}`);assert(actual>=0&&actual<=1);
  maxAbsoluteError=Math.max(error,maxAbsoluteError);valid++;}
}
const report={passed:true,kind:'formula-and-view-geometry-parity',scoreKind:api.scoreKind,cases:cases.length,
 valid,unknown,maxAbsoluteError,newShots:0,training:false,officialEntryValidated:false,
 note:'C++ formula/geometry matches current game JS; not tracker extraction, transport, video association, calibrated probability or terminal UI validation.'};
fs.writeFileSync(output,JSON.stringify(report,null,2));console.log(JSON.stringify(report));
