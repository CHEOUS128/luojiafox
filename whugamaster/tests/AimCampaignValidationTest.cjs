'use strict';
// Deliberately fabricated tiny validator fixtures, not game runs or emissions.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const sha=b=>createHash('sha256').update(b).digest('hex'),temp=fs.mkdtempSync(path.join(os.tmpdir(),'whuga-validator-'));
const write=(file,value)=>{fs.mkdirSync(path.dirname(file),{recursive:true});fs.writeFileSync(file,JSON.stringify(value,null,2)+'\n');};
const lines=(file,rows)=>fs.writeFileSync(file,rows.map(x=>JSON.stringify(x)).join('\n')+'\n');
function fixture(directory){
  const protocol={variants:[{name:'base',options:['--uv=baseline']},{name:'test',options:['--uv=pixel']}],scenes:[{name:'fixture',options:{}}],runs:1,shots:1,seed:9001,common:{clock:'measured'},split:'validator-unit'};
  write(path.join(directory,'protocol.json'),protocol);write(path.join(directory,'manifest.json'),{protocolSha256:sha(fs.readFileSync(path.join(directory,'protocol.json'))),workerSha256:'dummy'});
  const runs=[];
  for(const variant of protocol.variants){
    const folder=path.join(directory,variant.name);fs.mkdirSync(folder,{recursive:true});
    const source='synthetic validator fixture only',digest=sha(source),sourceFile=path.join(folder,'sources',digest,'dummy.txt');
    fs.mkdirSync(path.dirname(sourceFile),{recursive:true});fs.writeFileSync(sourceFile,source);
    const row={scene:'fixture',seed:9001,variant:variant.name,hits:1,shots:1,hitRate:1,eligibleRatio:1,workerP95:1,ageP95:50,errors:0,report:variant.name+'/report.json'};
    const report={hits:1,actualEmitted:1,workerSha256:'dummy',workerDependencyHashes:{fixture:'hash'},sourceHashes:{'dummy.txt':digest},publicSimulationProfile:{fixture:true},
      config:{workerOptions:variant.options,seed:9001,runId:'fixture',shots:1,split:'validator-unit',clock:'measured',extraComputeMs:0},
      workerArgs:['--tracking=baseline','--motion-gate',...variant.options]};
    write(path.join(folder,'report.json'),report);lines(path.join(folder,'shots.jsonl'),[{shotTime:1,hit:true,diagnostic:{control:{active:true},output:{status:'tracking'}}}]);
    lines(path.join(folder,'frames.jsonl'),[{kind:'request',captureTick:0,startTick:2,packet:{seq:1,prediction:{delaySeconds:2/60},armors:[]}},
      {kind:'result',frameId:1,captureTick:0,startTick:2,dueTick:3,applyTick:3,captureTime:0,wallRpcMs:1,chargedServiceMs:1}]);runs.push(row);
  }
  write(path.join(directory,'runs.json'),runs);
}
const change=(directory,relative,fn)=>{const file=path.join(directory,relative),data=JSON.parse(fs.readFileSync(file));fn(data);write(file,data);};
const cases=[['valid',()=>{},true],
  ['changed-protocol',d=>change(d,'protocol.json',x=>x.shots=2),false],
  ['unregistered-seed',d=>change(d,'runs.json',x=>x[1].seed=9999),false],
  ['unregistered-options',d=>change(d,'test/report.json',x=>x.config.workerOptions=['--uv=baseline']),false],
  ['different-runtime',d=>change(d,'test/report.json',x=>x.workerDependencyHashes.fixture='other'),false],
  ['actual-cli-mismatch',d=>change(d,'test/report.json',x=>x.workerArgs=['--uv=baseline']),false],
  ['hidden-compute-cost',d=>{const f=path.join(d,'test/frames.jsonl'),r=fs.readFileSync(f,'utf8').trim().split('\n').map(JSON.parse);r[1].wallRpcMs=100;lines(f,r);},false],
  ['duplicate-run',d=>change(d,'runs.json',x=>x[1]=x[0]),false]];
const results=[];
try{
  for(const [name,mutation,valid]of cases){const directory=path.join(temp,name);fixture(directory);mutation(directory);
    const run=spawnSync(process.execPath,[path.join(__dirname,'CompareCausalCampaign.cjs'),directory],{encoding:'utf8',windowsHide:true});
    assert.ifError(run.error);assert.equal(run.status===0,valid,name);results.push({name,expectedValid:valid,passed:true});
  }
  const report={passed:true,checks:results.length,cases:results,scope:'synthetic metadata validator fixtures only; zero real projectiles or worker runs'};
  if(process.argv[2]){fs.mkdirSync(path.dirname(process.argv[2]),{recursive:true});write(process.argv[2],report);}
  console.log(JSON.stringify(report));
}finally{
  assert.equal(path.dirname(path.resolve(temp)),path.resolve(os.tmpdir()));assert.ok(path.basename(temp).startsWith('whuga-validator-'));
  fs.rmSync(temp,{recursive:true,force:true});
}
