'use strict';
// Interface and causality checks only. Known scene state projects the fixture
// pixels and is separately poisoned for scoring-isolation tests. No hit rate.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const {createHash}=require('node:crypto');
const {assertObservationContract,canonicalObservation,semanticOutput}=require('./aim-research-contract.cjs');
const root=path.resolve(__dirname,'..');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const executable=path.resolve(option('worker',process.env.WHUGA_WORKER_EXE||path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe')));
const reportPath=path.resolve(option('report',path.join(root,'开发记录/自瞄研究_20261202/contract/contract-report.json')));
const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
const session='31415926535897932384626433832795',otherSession='27182818284590452353602874713526';
const checks=[],findings=[];
function check(name,action) {action();checks.push({name,passed:true});}
function run(frames) {
  const result=spawnSync(executable,['--tracking=baseline','--motion-gate'],{
    input:frames.map(f=>JSON.stringify(f)).join('\n')+'\n',encoding:'utf8',windowsHide:true,
    timeout:30000,maxBuffer:32*1024*1024});
  assert.ifError(result.error);assert.equal(result.status,0,result.stderr);
  const outputs=result.stdout.trim().split(/\r?\n/).map(JSON.parse);
  assert.equal(outputs.length,frames.length,'one response per packet');
  return outputs;
}
function plate(x=4,z=0,angle=0,width=.24,height=.16) {
  const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>{
    const px=x-r*width*Math.sin(angle)/2,pz=z+r*width*Math.cos(angle)/2,py=u*height/2;
    return [camera.cx+camera.fx*pz/px,camera.cy-camera.fy*py/px];
  });
  return {points,color:'blue',number:3,type:'small',width,height};
}
function frame(seq,armors=[plate(4,seq*.002)],extra={}) {
  return {schema:'whuga-observation-v1',session,seq,time:seq*.04,reset:seq===1,camera,
    yaw:0,pitch:0,armors,prediction:{speed:22,gravity:9.7833,delaySeconds:0},...extra};
}
function equivalent(a,b) {
  assert.equal(a.length,b.length);
  for(let i=0;i<a.length;i++)assert.deepEqual(semanticOutput(a[i]),semanticOutput(b[i]),'semantic output frame '+i);
}
function lifecycleEquivalent(actual,expected) {
  // Tracker is exactly restarted. The existing worker retains a TinyMPC
  // workspace across lifecycle resets, producing ~1e-10 rate differences.
  // Check all semantic values, with a declared 1e-7 absolute numeric tolerance;
  // independently require the estimated position/velocity to reset exactly.
  const a=semanticOutput(actual),b=semanticOutput(expected);
  assert.deepEqual(a.position,b.position);assert.deepEqual(a.center,b.center);assert.deepEqual(a.velocity,b.velocity);
  function compare(x,y,at='output') {
    if(typeof x==='number'&&typeof y==='number') {
      assert.ok(Number.isFinite(x)&&Number.isFinite(y)&&Math.abs(x-y)<=1e-7,at+': lifecycle difference');return;
    }
    if(x&&y&&typeof x==='object'&&typeof y==='object') {
      assert.deepEqual(Object.keys(x),Object.keys(y),at+': keys');
      for(const key of Object.keys(x))compare(x[key],y[key],at+'.'+key);return;
    }
    assert.deepEqual(x,y,at);
  }
  compare(a,b);
}
function firstDifference(a,b) {
  const index=a.findIndex((value,i)=>JSON.stringify(semanticOutput(value))!==JSON.stringify(semanticOutput(b[i])));
  if(index<0)return null;
  const pick=o=>({status:o.status,position:o.position,center:o.center,velocity:o.velocity,yaw:o.yaw,pitch:o.pitch,selectedArmor:o.selectedArmor});
  return {frame:index+1,a:pick(a[index]),b:pick(b[index])};
}
const packets=Array.from({length:45},(_,i)=>frame(i+1));
check('legal fixture has only approved observation inputs',()=>packets.forEach(assertObservationContract));
const base=run(packets);
check('fixture establishes a valid relative track',()=>assert.ok(base.at(-1).valid&&base.at(-1).status==='tracking'));
check('camera-origin and apparent relative-velocity semantics are explicit',()=>{
  assert.equal(base.at(-1).coordinateFrame,'rotation-stabilized-camera-origin');
  assert.match(base.at(-1).velocityMeaning,/not separated/);
});
check('replay deterministic after omitting only wall-time costs',()=>equivalent(base,run(packets)));

// A separate evaluation envelope is never accepted as a worker packet. The
// harness explicitly selects .observation; changing scorerOnly cannot affect it.
const evidence=packets.map((observation,i)=>({observation:structuredClone(observation),scorerOnly:{
  targetPosition:[4,0,i*.002],ownPosition:[0,0,0],targetVelocity:[0,0,.05],
  targetId:17,scene:'straight',futurePath:[[4,0,100]],seed:10001}}));
const poisoned=structuredClone(evidence);
for(const row of poisoned)row.scorerOnly={targetPosition:[-999,100,999],ownPosition:[100,100,100],
  targetVelocity:[1000,-1000,1000],targetId:998,scene:'unrelated-label',futurePath:[],seed:777};
check('scoring envelopes are rejected at the observation boundary',()=>assert.throws(()=>canonicalObservation(evidence[0]),/unapproved|missing/));
check('poisoning scoring truth and motion labels leaves packet bytes unchanged',()=>{
  assert.deepEqual(evidence.map(e=>canonicalObservation(e.observation)),poisoned.map(e=>canonicalObservation(e.observation)));
});
check('poisoning scoring truth leaves all algorithm semantic outputs unchanged',()=>{
  equivalent(run(evidence.map(e=>canonicalObservation(e.observation))),run(poisoned.map(e=>canonicalObservation(e.observation))));
});

const bad=[];
function malicious(name,edit) {const packet=structuredClone(packets[0]);edit(packet);bad.push({name,packet});}
for(const field of ['observer','position','ownVelocity','targetVelocity','targetPosition','futurePath','targetId','scene','seed','scorerOnly'])
  malicious('frame.'+field,p=>{p[field]=[1,2,3];});
for(const field of ['position','velocity','depth'])malicious('camera.'+field,p=>{p.camera[field]=[1,2,3];});
for(const field of ['id','panelId','objectId','worldPosition','velocity','futurePosition','lowPosture'])
  malicious('armor.'+field,p=>{p.armors[0][field]=[1,2,3];});
for(const field of ['origin','ownVelocity','targetVelocity','futurePath'])
  malicious('prediction.'+field,p=>{p.prediction[field]=[1,2,3];});
const rejected=run(bad.map(b=>b.packet));
for(let i=0;i<bad.length;i++) {
  const {name,packet}=bad[i];
  check('research boundary rejects '+name,()=>assert.throws(()=>canonicalObservation(packet),/unapproved/));
  check('worker rejects '+name,()=>{
    assert.equal(rejected[i].status,'error');assert.equal(rejected[i].valid,false);
    assert.match(rejected[i].error,/unapproved observation field/);
  });
}

// Same physical relative history is all the algorithm sees. Distinct global
// trajectories are evaluation data, not an extra velocity observation.
check('indistinguishable own/target translation has identical algorithm outputs',()=>{
  const a=packets.map(observation=>({observation,scorerOnly:{ownWorldMotion:'moving',targetWorldMotion:'static'}}));
  const b=packets.map(observation=>({observation,scorerOnly:{ownWorldMotion:'static',targetWorldMotion:'moving'}}));
  equivalent(run(a.map(e=>canonicalObservation(e.observation))),run(b.map(e=>canonicalObservation(e.observation))));
});

// Test list permutation both raw and through a deterministic, observation-only
// ordering. Equal distances are deliberate: a stable engine list must not be an
// implicit plate identity when hypotheses are initially ambiguous.
const multi=Array.from({length:30},(_,i)=>frame(i+1,[plate(4,-.16,Math.PI/4),plate(4,.16,-Math.PI/4)]));
const permuted=multi.map((p,i)=>({...structuredClone(p),armors:structuredClone(i%2===0?p.armors.slice().reverse():p.armors)}));
const rawA=run(multi),rawB=run(permuted),difference=firstDifference(rawA,rawB);
findings.push({name:'raw-worker-list-permutation',passed:difference===null,firstDifference:difference,
  meaning:difference?'Existing worker depends on initial ordering for an ambiguous observation set. This is a recorded baseline limitation, not a repaired production behavior.':'No list-order dependence found in this fixture; this does not prove all associations are invariant.'});
check('canonicalization uses pixels and legal fields and is permutation invariant',()=>{
  for(let i=0;i<multi.length;i++)assert.deepEqual(canonicalObservation(multi[i]),canonicalObservation(permuted[i]));
});
check('canonicalized list permutations produce identical worker outputs',()=>equivalent(run(multi.map(canonicalObservation)),run(permuted.map(canonicalObservation))));
check('canonicalization never mutates original observations',()=>assert.deepEqual(multi[0].armors[0],plate(4,-.16,Math.PI/4)));

for(const [name,edit] of [
  ['duplicate sequence',p=>{p.seq=1;p.time=.08;}],
  ['duplicate capture time',p=>{p.seq=2;p.time=.04;}],
  ['old capture time',p=>{p.seq=2;p.time=.02;}],
  ['old sequence',p=>{p.seq=0;p.time=.08;}],
  ['session changed without reset',p=>{p.session=otherSession;}]
]) {
  const next=frame(2);edit(next);
  check('worker rejects '+name,()=>{
    const out=run([packets[0],next]);assert.equal(out[1].status,'error');assert.equal(out[1].valid,false);
  });
}
check('explicit new session reset discards earlier motion estimate',()=>{
  const reset=frame(1,[plate(4,-.3)],{session:otherSession,time:.01,reset:true});
  const output=run([...packets,reset]);
  lifecycleEquivalent(output.at(-1),run([reset])[0]);
  assert.equal(output.at(-1).status,'detecting');
});
check('same-session explicit posture/lifecycle reset discards earlier motion estimate',()=>{
  const reset=frame(1,[plate(4,-.3)],{time:.01,reset:true});
  const output=run([...packets,reset]);
  lifecycleEquivalent(output.at(-1),run([reset])[0]);
});
check('worker recovers with clean confirmation after malformed input',()=>{
  const clean=frame(2,[plate(4,.3)]),recovered=run([packets[0],bad[0].packet,clean]);
  assert.equal(recovered[1].status,'error');assert.equal(recovered[2].status,'detecting');
});
check('unobserved frame cannot remain control eligible beyond the grace interval',()=>{
  const missing=Array.from({length:10},(_,i)=>frame(46+i,[]));
  const output=run([...packets,...missing]);
  assert.equal(output.at(-1).status,'lost');assert.equal(output.at(-1).controlEligible,false);
});

const result={schema:'whuga-aim-research-contract-v1',date:'2026-12-02',passed:true,
  rawPermutationFixturePassed:!difference,
  worker:{path:executable,sha256:createHash('sha256').update(fs.readFileSync(executable)).digest('hex'),build:base[0].build,args:['--tracking=baseline','--motion-gate']},
  checks:checks.length,results:checks,findings,
  inputProfile:'ideal-corners-with-declared-nominal-geometry',
  evidenceScope:'Synthetic interface/geometry replay only; no projectile emissions, normal EXE/F11, detector, or official competition acceptance.',
  assumptions:['Fixture supplies known nominal plate dimensions and correct class/color to isolate the back-end. This is the explicit ideal-input tier.',
    'A transfer-required RGB tier must obtain class/geometry hypotheses from the detector and public configuration, not from the hidden actual panel.',
    'Truth poisoning proves this test envelope/observation boundary, not operating-system process isolation or absence of all possible leakage.',
    'Canonical ordering is research-only adaptation; production worker and EXE are unchanged.',
    'Lifecycle reset compares exact tracker position/center/velocity and all other semantic numbers at 1e-7 absolute tolerance because the original Planner workspace is retained.',
    'The raw permutation finding covers this fixture only, and is separate from the canonical research-boundary check. It is not proof of invariance for all associations.'],
  sourceSha256:createHash('sha256').update(fs.readFileSync(__filename)).digest('hex')};
fs.mkdirSync(path.dirname(reportPath),{recursive:true});
const fixturePath=path.join(path.dirname(reportPath),'contract-inputs.jsonl');
const fixtureRows=[...packets.map((packet,i)=>({group:'baseline',ordinal:i+1,packet})),
  ...multi.map((packet,i)=>({group:'ambiguous-multiple',ordinal:i+1,packet})),
  ...permuted.map((packet,i)=>({group:'permuted-multiple',ordinal:i+1,packet})),
  ...bad.map(({name,packet},i)=>({group:'rejected-fields',name,ordinal:i+1,packet}))];
const fixtureText=fixtureRows.map(row=>JSON.stringify(row)).join('\n')+'\n';
fs.writeFileSync(fixturePath,fixtureText);
result.dataFiles=[{path:fixturePath,rows:fixtureRows.length,sha256:createHash('sha256').update(fixtureText).digest('hex'),
  description:'Synthetic input packets; rejected-fields group deliberately contains forbidden fields and must never pass the observation boundary.'}];
fs.writeFileSync(reportPath,JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify({test:'whuga-aim-research-contract',checks:result.checks,passed:result.passed,
  rawListPermutationPassed:!difference,report:reportPath,emittedProjectiles:0}));
