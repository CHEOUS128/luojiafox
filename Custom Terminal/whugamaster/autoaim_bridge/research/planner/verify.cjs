'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),crypto=require('node:crypto');
const game=path.resolve(__dirname,'../../..'),dest=path.resolve(process.argv[2]),out=path.resolve(process.argv[3]);
fs.mkdirSync(out,{recursive:true});
const baseline=path.join(game,'autoaim_bridge/bin/whuga-autoaim-game.exe'),exe=path.join(dest,'bin/whuga-autoaim-game.exe');
const sha=p=>crypto.createHash('sha256').update(fs.readFileSync(p)).digest('hex');
let checks=0;const check=(x,m)=>{assert.ok(x,m);checks++;};
function run(file,args,input){const r=spawnSync(file,args,{input:input.map(x=>JSON.stringify(x)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:120000,maxBuffer:64*1024*1024});assert.ifError(r.error);assert.equal(r.status,0,r.stderr);return r.stdout.trim().split(/\r?\n/).map(JSON.parse);}
function frames(radial,lateral){return Array.from({length:120},(_,i)=>{const t=(i+1)*.02,width=.247,height=.1736,x=8+radial*t,z=lateral*t,camera={width:960,height:540,fx:600,fy:600,cx:480,cy:270};
  return {schema:'whuga-observation-v1',session:'abcdef0123456789abcdef0123456789',seq:i+1,time:t,reset:i===0,camera,yaw:0,pitch:0,
    armors:[{points:[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>[480+600*(z+r*width/2)/x,270-600*u*height/2/x]),width,height,color:'red',number:3,type:'small'}],prediction:{speed:22,gravity:9.7833,delaySeconds:.02}};});}
const clean=r=>{const{processingMs,plannerCandidate,planSequence,...v}=r;return v;};
const common=['--tracking=baseline','--motion-gate'],cases=[];
for(const [radial,lateral]of[[0,0],[-1,0],[1,0],[0,.5],[-1,.5]]){
  const input=frames(radial,lateral),base=run(baseline,common,input),def=run(exe,common,input);
  const sequence=run(exe,[...common,'--planner-sequence=on'],input);
  const direct=run(exe,[...common,'--planner-output=direct','--planner-sequence=on'],input);
  const hyst=run(exe,[...common,'--planner-plate=hysteresis'],input);
  let valid=0;
  for(let i=0;i<input.length;i++){
    assert.deepEqual(clean(base[i]),clean(def[i]));checks++;
    for(const row of [sequence[i],direct[i],hyst[i]]){check(row.status!=='error','legal observations accepted');assert.deepEqual(row.position,def[i].position);checks++;}
    if(!sequence[i].valid)continue;valid++;
    const seq=sequence[i].planSequence;check(seq.samples.length===41&&seq.dt===.01&&seq.validUntilSeconds===.4,'full horizon');
    check(seq.referenceTime===sequence[i].planningTime,'reference time');
    assert.deepEqual(seq.samples[0],[sequence[i].yaw,sequence[i].pitch,sequence[i].yawRate,sequence[i].pitchRate]);checks++;
    check(seq.samples.every(r=>r.every(Number.isFinite)),'finite sequence');
    check(direct[i].yaw===direct[i].predictedTargetYaw&&direct[i].pitch===direct[i].predictedTargetPitch,'direct reference');
    check(hyst[i].quality.valid===false&&hyst[i].quality.reason==='research_plate_policy_quality_not_evaluated','hysteresis quality not mislabeled');
    check(sequence[i].build==='whuga-game-planner-research-20261202-v2','candidate identity');
  }
  const label=`radial-${radial}-lateral-${lateral}`;
  for(const[n,data]of Object.entries({input,baseline:base,default:def,sequence,direct,hysteresis:hyst}))fs.writeFileSync(path.join(out,label+'-'+n+'.jsonl'),data.map(x=>JSON.stringify(x)).join('\n')+'\n');
  check(valid>100,'tracking produces plans');cases.push({radial,lateral,frames:input.length,valid});
}
for(const field of ['observer','ownVelocity','targetPosition','futurePath']){
  const data=frames(0,0).slice(0,1);data[0][field]=[0,0,0];const r=run(exe,[...common,'--planner-sequence=on'],data)[0];check(r.status==='error'&&!r.valid,'hidden field refused');
}
const Control=require(path.join(dest,'controller-sequence.cjs'));
const Original=require(path.join(dest,'controller-baseline.cjs'));
const make=(f,df,extra={})=>({status:'tracking',valid:true,planControl:true,controlEligible:true,matchedThisFrame:true,lastMatchAge:0,
  inputProfile:'competition-observation-v1',time:0,planningTime:0,predictionDelaySeconds:0,yaw:f(0),pitch:0,yawRate:df(0),pitchRate:0,
  planSequence:{schema:'whuga-estimated-plan-sequence-v1',referenceTime:0,dt:.01,validUntilSeconds:.4,samples:Array.from({length:41},(_,i)=>[Math.atan2(Math.sin(f(i*.01)),Math.cos(f(i*.01))),0,df(i*.01),0])},...extra});
// All pre-existing 344 controller assertions execute unchanged against the new
// controller's missing-sequence path, including jitter and midpoint checks.
const oldTest=fs.readFileSync(path.join(game,'tests/AimControlTest.cjs'),'utf8');
new Function('require',oldTest)(name=>name==='../web/aim-control.js'?Control:require(name));
const wrap=x=>Math.atan2(Math.sin(x),Math.cos(x));
for(const age of [0,.04,.1]){
  const c=new Control(),dt=1/120,now=1000;
  const row=make(t=>.1*t*t,t=>.2*t,{predictionDelaySeconds:.08,planningTime:.08,time:0});row.planSequence.referenceTime=.08;
  c.accept(row,now,{ageMs:(age+.08)*1000});const r=c.step({yaw:0,pitch:0},dt,now+dt*1000),t=age+dt/2;
  const weight=Math.min(1,Math.max(0,(.4-age-dt)/(.4-.08)));
  const expected=(.2*t+16*.1*t*t)*weight*dt/2;
  check(Math.abs(r.yaw-expected)<1e-12,'midpoint Hermite and delay counted once');
}
{
  const c=new Control(),row=make(t=>Math.PI-.01+.4*t,()=>.4);c.accept(row,1000);
  const r=c.step({yaw:Math.PI-.01,pitch:0},1/60,1016.666666666667);
  check(r.active&&Math.abs(wrap(r.yaw-(Math.PI-.01)))<.01,'yaw wrap interpolation');
  c.accept({...row,status:'temp_lost',matchedThisFrame:false,lastMatchAge:.05},1020);check(c.state.mode==='coasting','coast uses existing policy');
  c.accept({valid:false,status:'lost'},1040);check(!c.active&&c._target===null,'lost clears sequence');
  c.accept(row,2000);c.step({yaw:row.yaw,pitch:0},.01,2401);check(!c.active&&c.state.reason==='stale','same production 400ms expiry');
  const bad=JSON.parse(JSON.stringify(row));bad.planSequence.referenceTime=1;c.accept(bad,3000);check(!c.active&&c.state.reason==='invalid_sequence','bad reference time clears');
}
{
  // Irregular arrivals, equal linear plans must follow the same path for ages
  // below the legacy 120ms cap; limiting and acceleration remain unchanged.
  const a=new Control(),b=new Original();let now=1000,va={yaw:0,pitch:0},vb={...va};
  for(let i=0;i<160;i++){
    const dt=[1/60,1/30,1/120,.023][i%4];
    if(i%3===0){const t=(now-1000)/1000,row=make(s=>.2*(t+s),()=>.2,{planningTime:t,time:t});row.planSequence.referenceTime=t;
      a.accept(row,now);const{planSequence,...legacy}=row;b.accept(legacy,now);}
    now+=dt*1000;va=a.step(va,dt,now);vb=b.step(vb,dt,now);
    check(Math.abs(wrap(va.yaw-vb.yaw))<1e-10,'irregular linear same controller');
  }
}
const manifest=JSON.parse(fs.readFileSync(path.join(dest,'source-manifest.json')));
for(const row of manifest.files)check(sha(path.join(manifest.source,row.path))===row.sha256,'frozen source unchanged');
const report={schema:'planner-candidate-module-v2',passed:true,checks,existingControllerAssertions:344,actualProjectileEmissions:0,cases,
  candidate:exe,candidateSha256:sha(exe),baselineSha256:sha(baseline),controller:path.join(dest,'controller-sequence.cjs'),controllerSha256:sha(path.join(dest,'controller-sequence.cjs')),
  scope:'same causal corner packets; no projectile hit-rate claim; direct retains MPC work for output-only ablation; hysteresis quality intentionally unavailable'};
fs.writeFileSync(path.join(out,'module-report.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
