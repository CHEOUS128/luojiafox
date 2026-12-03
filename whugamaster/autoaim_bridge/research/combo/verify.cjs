'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),crypto=require('node:crypto'),{spawnSync}=require('node:child_process');
const game=path.resolve(__dirname,'../../..'),dest=path.resolve(process.argv[2]),out=path.resolve(process.argv[3]),manifest=JSON.parse(fs.readFileSync(path.join(dest,'source-manifest.json')));
fs.mkdirSync(out,{recursive:true});
const exe=path.join(dest,'bin/whuga-autoaim-game.exe'),native=manifest.native;
const baseline=native?path.join(dest,'../native-observation-v1/bin/whuga-autoaim-game.exe'):path.join(game,'autoaim_bridge/bin/whuga-autoaim-game.exe');
const common=['--tracking=baseline','--motion-gate'];let checks=0;
const check=(v,m)=>{assert.ok(v,m);checks++;},sha=p=>crypto.createHash('sha256').update(fs.readFileSync(p)).digest('hex');
function run(file,args,input){const p=spawnSync(file,args,{input:input.map(r=>JSON.stringify(r)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:120000,maxBuffer:64*1024*1024});assert.ifError(p.error);assert.equal(p.status,0,p.stderr);const rows=p.stdout.trim().split(/\r?\n/).map(JSON.parse);assert.equal(rows.length,input.length);return rows;}
function frames(radial,lateral){return Array.from({length:120},(_,i)=>{const t=(i+1)*.02,width=.247,height=.1736,x=8+radial*t,z=lateral*t;return {schema:'whuga-observation-v1',session:'abcdef0123456789abcdef0123456789',seq:i+1,time:t,reset:i===0,camera:{width:960,height:540,fx:600,fy:600,cx:480,cy:270},yaw:0,pitch:0,armors:[{points:[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>[480+600*(z+r*width/2)/x,270-600*u*height/2/x]),width,height,color:'red',number:3,type:'small'}],prediction:{speed:22,gravity:9.7833,delaySeconds:.02}};});}
// Only elapsed processing time and explicitly additive research diagnostics are
// excluded. Angles, rates, positions, velocities, status, quality and timing are
// all compared exactly; build identity must match its own mathematical baseline.
function clean(r){const {processingMs,plannerCandidate,planSequence,dynamicsDiagnostics,researchHealth,researchRadius,researchObservation,...v}=r;return v;}
function save(label,rows){fs.writeFileSync(path.join(out,label+'.jsonl'),rows.map(r=>JSON.stringify(r)).join('\n')+'\n');}
const modes=[
 ['ca-health-radius-sequence',['--dynamics=ca','--health=prior95','--radius-policy=continuous','--planner-sequence=on']],
 ['singer-health-radius-direct',['--dynamics=singer','--health=prior95','--radius-policy=continuous','--planner-output=direct','--planner-sequence=on']],
 ['singer-health-radius-hysteresis',['--dynamics=singer','--health=prior95','--radius-policy=continuous','--planner-plate=hysteresis','--planner-sequence=on']],
 ['ca-health-radius-huber',['--dynamics=ca','--health=prior95','--radius-policy=continuous','--robust=huber']],
];
if(!native)modes.push(['singer-health-radius-c4',['--dynamics=singer','--health=prior95','--radius-policy=continuous','--measurement=pixel','--association=mahalanobis','--robust=huber','--planner-sequence=on']]);
const cases=[];
for(const [radial,lateral]of[[0,0],[-1,0],[1,0],[0,.5],[-1,.5]]){
 const input=frames(radial,lateral),label=`radial-${radial}-lateral-${lateral}`,base=run(baseline,common,input),def=run(exe,common,input);
 save(label+'-input',input);save(label+'-baseline',base);save(label+'-default',def);
 for(let i=0;i<input.length;i++){assert.deepEqual(clean(def[i]),clean(base[i]));checks++;}
 const results=[];
 for(const[name,args]of modes){const rows=run(exe,[...common,...args],input);save(label+'-'+name,rows);let valid=0,extended=0;
  for(const row of rows){check(row.status!=='error','legal combined observations accepted');
   if(row.dynamicsDiagnostics){extended++;check(row.dynamicsDiagnostics.dimensions===14,'combined dimension 14');check(row.dynamicsDiagnostics.apparentAcceleration.every(Number.isFinite),'combined acceleration finite');}
   if(row.valid){valid++;check([row.yaw,row.pitch,row.yawRate,row.pitchRate,...row.position,...row.velocity].every(Number.isFinite),'combined control/state finite');}
   if(row.planSequence)check(row.planSequence.samples.length===41&&row.planSequence.samples.every(a=>a.every(Number.isFinite)),'combined full sequence finite');
   if(row.quality?.valid)check(row.quality.features.every(Number.isFinite),'combined extended quality finite');
  }
  check(valid>0&&extended>100,'combined model produces valid plans');results.push({name,args,frames:rows.length,valid,extended});
 }
 cases.push({radial,lateral,parityFrames:input.length,results});
}
const poisons=[
 ['observer',r=>{r.observer={position:[999,888,777]};}],
 ['prediction.origin',r=>{r.prediction.origin=[999,888,777];}],
 ['targetVelocity',r=>{r.targetVelocity=[999,888,777];}],
 ['scene',r=>{r.scene='stationary';}],
 ['armors.objectId',r=>{r.armors[0].objectId=42;}],
 ['armors.truthYaw',r=>{r.armors[0].truthYaw=.5;}],
 ['camera.worldPosition',r=>{r.camera.worldPosition=[999,888,777];}],
 ['future',r=>{r.future=[[999,888,777]];}],
];
const rejected=[];
for(const[name,mutate]of poisons)for(const mode of ['default','combined']){
 const input=frames(0,0).slice(0,1);mutate(input[0]);
 const row=run(exe,[...common,...(mode==='combined'?modes[1][1]:[])],input)[0];
 check(row.status==='error'&&row.valid===false&&row.error.startsWith('unapproved observation field:'),'hidden field rejected '+name+' '+mode);rejected.push({name,mode,input:input[0],output:row});
}
save('hidden-field-rejections',rejected);
const forbidden=[];
if(native)for(const option of ['--measurement=pixel','--association=mahalanobis'])for(const laterBaseline of [false,true]){
 const args=[...common,option,...(laterBaseline?[option.split('=')[0]+'=baseline']:[])],r=spawnSync(exe,args,{input:'',encoding:'utf8',windowsHide:true,timeout:10000});
 check(r.status!==0&&/native YPD forbids/.test(r.stderr+r.stdout),'native incompatible coordinates rejected');forbidden.push({args,exitCode:r.status,stdout:r.stdout,stderr:r.stderr});
}
for(const f of manifest.files)check(sha(path.join(manifest.source,f.path))===f.sha256,'frozen source unchanged');
const report={schema:'combo-module-v1',passed:true,native,checks,defaultParityFrames:600,hiddenFieldRejections:rejected.length,actualProjectileEmissions:0,cases,forbidden,
 candidate:exe,candidateSha256:sha(exe),baseline,baselineSha256:sha(baseline),controller:path.join(dest,'controller-sequence.cjs'),controllerSha256:sha(path.join(dest,'controller-sequence.cjs')),
 scope:native?'Native YPD math compared only with native-observation-v1. This is a game-protocol clone, not a Linux/CUDA competition-entry validation.':'Cartesian game observation math: default matches formal worker; combinations checked for finite dimensions and legal inputs. No projectile hit-rate claim.'};
fs.writeFileSync(path.join(out,'module-report.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify({native,passed:true,checks,defaultParityFrames:600,hiddenFieldRejections:rejected.length,candidate:exe,candidateSha256:report.candidateSha256}));
