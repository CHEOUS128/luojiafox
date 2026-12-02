'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..'),directory=path.resolve(process.argv[2]||path.join(root,'开发记录/自瞄研究续作_20261202/default-off'));fs.mkdirSync(directory,{recursive:true});
assert.ok(!fs.existsSync(path.join(directory,'report.json')),'Use a new output directory; retain previous default-off evidence.');
const old=path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe'),next=path.join(root,'autoaim_bridge/bin-research-default-v2/whuga-autoaim-game.exe');
const input=path.join(root,'开发记录/自瞄研究_20261202/E1_intercept/同输入逐帧'),checks=[],rows=[];
const sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const run=(exe,text)=>{const p=spawnSync(exe,['--tracking=baseline','--motion-gate'],{input:text,encoding:'utf8',windowsHide:true,maxBuffer:128*1024*1024,timeout:60000});assert.ifError(p.error);assert.equal(p.status,0,p.stderr);return p.stdout.trim().split(/\r?\n/).map(JSON.parse);};
const clean=output=>{const {processingMs,...rest}=output;return rest;};
for(const file of fs.readdirSync(input).filter(f=>f.endsWith('-input.jsonl'))){
  const text=fs.readFileSync(path.join(input,file),'utf8'),a=run(old,text),b=run(next,text);assert.equal(a.length,b.length);
  for(let i=0;i<a.length;i++){assert.deepEqual(clean(a[i]),clean(b[i]),file+' frame '+i);rows.push({source:file,frame:i+1,baseline:a[i],allOff:b[i]});}
  checks.push({input:file,frames:a.length,passed:true});
}
const rejected=[];
for(const option of ['--uv=pixel','--uv-joint=stacked','--uv-geometry=schmidt','--plate-choice=face-on','--motion-model=imm','--pnp-choice=history',
  '--yaw-search=bounded','--measurement=pixel','--robust=huber','--association=mahalanobis','--intercept=iterative','--pnp=sqpnp','--measurement=scaled']){
  const p=spawnSync(next,[option],{input:'',encoding:'utf8',windowsHide:true});assert.ifError(p.error);assert.notEqual(p.status,0,option);rejected.push(option);
}
const result={passed:true,baselineSha256:sha(old),candidateSha256:sha(next),parityFrames:rows.length,checks:rows.length+rejected.length,cases:checks,rejected,
  scope:'all nine research macros OFF, full old output equality except measured processing duration; zero projectiles'};
fs.writeFileSync(path.join(directory,'report.json'),JSON.stringify(result,null,2)+'\n');fs.writeFileSync(path.join(directory,'same-input.jsonl'),rows.map(x=>JSON.stringify(x)).join('\n')+'\n');
console.log(JSON.stringify(result));
