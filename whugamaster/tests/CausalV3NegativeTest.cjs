'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const {createHash}=require('node:crypto'),{rpc}=require('./aim-research-runtime-v3.cjs'),{canonicalObservation}=require('./aim-research-contract.cjs');
const campaign=path.resolve(process.argv[2]),out=path.resolve(process.argv[3]),worker=path.resolve(process.argv[4]);
assert.ok(!fs.existsSync(path.join(out,'result.json')));fs.mkdirSync(out,{recursive:true});
const rows=JSON.parse(fs.readFileSync(path.join(campaign,'runs.json'))),firstDir=path.dirname(path.join(campaign,rows[0].report));
const request=JSON.parse(fs.readFileSync(path.join(firstDir,'frames.jsonl'),'utf8').split(/\r?\n/).find(l=>l&&JSON.parse(l).kind==='request')).packet;
const mutations=[
 ['engine-observer',p=>{p.observer={position:[1,2,3]};}],['future-origin',p=>{p.prediction.origin=[1,2,3];}],
 ['target-velocity',p=>{p.targetVelocity=[1,2,3];}],['scene-label',p=>{p.scene='stationary';}],
 ['armor-id',p=>{p.armors[0].objectId=42;}],['armor-truth',p=>{p.armors[0].truthYaw=.5;}],
 ['camera-position',p=>{p.camera.worldPosition=[1,2,3];}],['future-track',p=>{p.future=[[1,2,3]];}]];
async function main(){
 const workerRpc=rpc(worker,['--tracking=baseline','--motion-gate'],{allowError:true}),cases=[];
 try{
  const accepted=await workerRpc.ask(request);assert.ok(accepted.status!=='error'&&!accepted.error,'Valid observation accepted');
  for(const [name,mutate]of mutations){
   const p=structuredClone(request);mutate(p);let contractRejected=false;try{canonicalObservation(p);}catch{contractRejected=true;}
   assert.ok(contractRejected,name+' local contract');const response=await workerRpc.ask(p);
   assert.ok(response.status==='error'||response.error,name+' actual worker rejects');cases.push({name,contractRejected,workerRejected:true});
  }
 }finally{await workerRpc.close();}
 const negative=[];
 const tests=[
  ['alter-hit',dir=>{const file=path.join(dir,rows[0].report),r=JSON.parse(fs.readFileSync(file));r.hits++;fs.writeFileSync(file,JSON.stringify(r));}],
  ['alter-worker',dir=>{const file=path.join(dir,rows[0].report),r=JSON.parse(fs.readFileSync(file));r.workerSha256='f'.repeat(64);fs.writeFileSync(file,JSON.stringify(r));}],
  ['alter-control',dir=>{const file=path.join(dir,rows[0].report),r=JSON.parse(fs.readFileSync(file));r.config.controllerOptions={gain:999};fs.writeFileSync(file,JSON.stringify(r));}],
  ['alter-time',dir=>{const file=path.join(path.dirname(path.join(dir,rows[0].report)),'frames.jsonl'),r=fs.readFileSync(file,'utf8').trim().split(/\r?\n/).map(JSON.parse);const found=r.find(x=>x.kind==='result');found.dueTick=found.startTick-1;fs.writeFileSync(file,r.map(JSON.stringify).join('\n')+'\n');}],
  ['alter-trajectory',dir=>{const file=path.join(path.dirname(path.join(dir,rows[0].report)),'scorer-truth.jsonl'),r=fs.readFileSync(file,'utf8').trim().split(/\r?\n/).map(JSON.parse);r[0].target.position[0]+=1;fs.writeFileSync(file,r.map(JSON.stringify).join('\n')+'\n');}],
  ['alter-protocol',dir=>{const file=path.join(dir,'protocol.json'),r=JSON.parse(fs.readFileSync(file));r.shots++;fs.writeFileSync(file,JSON.stringify(r));}]
 ];
 for(const [name,mutate]of tests){
  const dir=path.join(out,name);fs.cpSync(campaign,dir,{recursive:true,filter:source=>!path.relative(campaign,source).startsWith('artifacts')});
  const manifestFile=path.join(dir,'manifest.json'),manifest=JSON.parse(fs.readFileSync(manifestFile));
  for(const v of manifest.variants)for(const artifact of Object.values(v.artifacts??{}))artifact.path=path.relative(dir,path.join(campaign,artifact.path));
  fs.writeFileSync(manifestFile,JSON.stringify(manifest));mutate(dir);
  const run=spawnSync(process.execPath,[path.join(__dirname,'CompareCausalCampaignV3.cjs'),dir],{encoding:'utf8',windowsHide:true});
  assert.ifError(run.error);assert.notEqual(run.status,0,name+' must be rejected');fs.writeFileSync(path.join(dir,'expected-rejection.txt'),run.stdout+run.stderr);negative.push({name,rejected:true});
 }
 const result={passed:true,worker,workerSha256:createHash('sha256').update(fs.readFileSync(worker)).digest('hex'),legalAccepted:true,cases,negative,
  newProjectileEmissions:0,meaning:'Malformed worker requests and corrupted copies of prior smoke evidence. Copies are not new runs or shots.'};
 fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify({passed:true,workerPoisonCases:cases.length,comparisonNegativeCases:negative.length,newProjectileEmissions:0}));
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
