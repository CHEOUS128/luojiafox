'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),crypto=require('node:crypto');
const game=path.resolve(__dirname,'../../..'),dest=path.resolve(process.argv[2]),out=path.resolve(process.argv[3]);fs.mkdirSync(out,{recursive:true});
const baseline=path.join(game,'autoaim_bridge/bin/whuga-autoaim-game.exe'),exe=path.join(dest,'bin/whuga-autoaim-game.exe');
const sha=p=>crypto.createHash('sha256').update(fs.readFileSync(p)).digest('hex');let checks=0;
const check=(x,m)=>{assert.ok(x,m);checks++;};
function run(file,args,input){const r=spawnSync(file,args,{input:input.map(x=>JSON.stringify(x)).join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:120000,maxBuffer:64*1024*1024});assert.ifError(r.error);assert.equal(r.status,0,r.stderr);return r.stdout.trim().split(/\r?\n/).map(JSON.parse);}
function frames(radial,lateral,acceleration=0){return Array.from({length:120},(_,i)=>{const t=(i+1)*.02,width=.247,height=.1736,x=8+radial*t+.5*acceleration*t*t,z=lateral*t,camera={width:960,height:540,fx:600,fy:600,cx:480,cy:270};
  return {schema:'whuga-observation-v1',session:'abcdef0123456789abcdef0123456789',seq:i+1,time:t,reset:i===0,camera,yaw:0,pitch:0,
    armors:[{points:[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u])=>[480+600*(z+r*width/2)/x,270-600*u*height/2/x]),width,height,color:'red',number:3,type:'small'}],prediction:{speed:22,gravity:9.7833,delaySeconds:.02}};});}
const clean=r=>{const{processingMs,dynamicsDiagnostics,...v}=r;return v;};
const common=['--tracking=baseline','--motion-gate'],cases=[];
for(const[radial,lateral,a]of[[0,0,0],[-1,0,0],[1,0,0],[0,.5,0],[-1,.5,0],[0,0,.4],[0,.4,-.4]]){
  const input=frames(radial,lateral,a),base=run(baseline,common,input),cv=run(exe,[...common,'--dynamics=cv'],input),ca=run(exe,[...common,'--dynamics=ca'],input),singer=run(exe,[...common,'--dynamics=singer'],input);
  for(let i=0;i<input.length;i++){
    assert.deepEqual(clean(base[i]),clean(cv[i]));checks++;
    for(const row of [ca[i],singer[i]]){
      check(row.status!=='error','legal model input accepted');
      if(row.dynamicsDiagnostics){check(row.dynamicsDiagnostics.dimensions===14,'state extended');check(row.dynamicsDiagnostics.apparentAcceleration.every(Number.isFinite),'finite estimated acceleration');}
      if(row.valid){check(Number.isFinite(row.yaw)&&Number.isFinite(row.pitch),'finite plan');check(row.build.includes('dynamics-'),'candidate identity');}
      if(row.quality.valid)check(row.quality.features.every(Number.isFinite),'extended quality projection finite');
    }
  }
  const label=`radial-${radial}-lateral-${lateral}-accel-${a}`;
  for(const[n,rows]of Object.entries({input,baseline:base,cv,ca,singer}))fs.writeFileSync(path.join(out,label+'-'+n+'.jsonl'),rows.map(r=>JSON.stringify(r)).join('\n')+'\n');
  cases.push({radial,lateral,inputAcceleration:a,frames:input.length,caValid:ca.filter(r=>r.valid).length,singerValid:singer.filter(r=>r.valid).length,
    finalCAAcceleration:ca.at(-1).dynamicsDiagnostics?.apparentAcceleration,finalSingerAcceleration:singer.at(-1).dynamicsDiagnostics?.apparentAcceleration});
}
for(const field of ['observer','ownVelocity','targetPosition','futurePath']){const data=frames(0,0).slice(0,1);data[0][field]=[0,0,0];for(const mode of ['ca','singer']){const r=run(exe,[...common,'--dynamics='+mode],data)[0];check(r.status==='error'&&!r.valid,'hidden field refused');}}
const model=spawnSync(path.join(dest,'build/whuga-dynamics-model-test.exe'),[],{encoding:'utf8',windowsHide:true});assert.equal(model.status,0,model.stderr);const math=JSON.parse(model.stdout);check(math.passed,'transition/noise independent numerical checks');
fs.writeFileSync(path.join(out,'model-math.json'),JSON.stringify(math,null,2)+'\n');
const manifest=JSON.parse(fs.readFileSync(path.join(dest,'source-manifest.json')));for(const row of manifest.files)check(sha(path.join(manifest.source,row.path))===row.sha256,'source frozen');
const report={schema:'dynamics-candidate-module-v2',passed:true,checks,mathChecks:math.checks,actualProjectileEmissions:0,cases,candidate:exe,candidateSha256:sha(exe),baselineSha256:sha(baseline),
  scope:'CV all-field parity over 840 identical observations; extended state/quality finite; no projectile hit-rate result. Translation acceleration is apparent relative acceleration only.'};
fs.writeFileSync(path.join(out,'module-report.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
