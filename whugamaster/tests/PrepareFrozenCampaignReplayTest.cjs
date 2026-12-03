'use strict';
// File-only fixtures. Fake EXE/DLL bytes cannot run; controller text throws if
// accidentally loaded. All child-process APIs are guarded during this check.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {createHash}=require('node:crypto'),child=require('node:child_process');
const root=path.resolve(process.argv[2]??path.join(__dirname,'../开发记录/自瞄总评_20261202/audit/replay-prepare-module-check'));
assert.ok(!fs.existsSync(root),'Use a new audit directory; prior fixture evidence must be retained');
fs.mkdirSync(root,{recursive:true});
const targetFile=path.join(__dirname,'PrepareFrozenCampaignReplay.cjs');
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
const fileSha=file=>sha(fs.readFileSync(file));
const testSourceSha=fileSha(__filename),targetSourceSha=fileSha(targetFile);
let assertions=0,spawnAttempts=0;
const cases=[],fixtures=[];
const check=(condition,message)=>{assertions++;assert.ok(condition,message);};
const equal=(a,b,message)=>{assertions++;assert.deepEqual(a,b,message);};
const childOriginals={};
for(const key of ['spawn','spawnSync','exec','execSync','execFile','execFileSync','fork']){
  childOriginals[key]=child[key];child[key]=()=>{spawnAttempts++;throw new Error('No child process may run in replay preparation fixture');};
}
const {prepareFrozenCampaignReplay}=require('./PrepareFrozenCampaignReplay.cjs');
const deps=['game-tracking.json','planner-standard3.yaml','hit-calibration.json','opencv_world4120.dll'];
function write(file,bytes){fs.mkdirSync(path.dirname(file),{recursive:true});fs.writeFileSync(file,bytes,{flag:'wx'});}
function fixture(name,mutate){
  const dir=path.join(root,name,'original');fs.mkdirSync(dir,{recursive:true});
  function artifact(basename,text){
    const bytes=Buffer.from(text),hash=sha(bytes),relative=path.join('artifacts',hash,basename),destination=path.join(dir,relative);
    if(!fs.existsSync(destination))write(destination,bytes);
    return {sha256:hash,path:relative};
  }
  const oldWorker='C:\\deliberately-absent-cache\\bin\\fake-worker.exe';
  const oldController='C:\\frozen-fixture\\ui\\controller.cjs';
  const oldSources=['C:\\frozen-fixture\\ui\\lib\\helper.cjs','C:\\frozen-fixture\\shared\\helper.cjs'];
  const protocol={name:'fixture-campaign',split:'exploration',seed:789123,runs:2,shots:3,worker:oldWorker,
    common:{clock:'fixed','noise-pixels':0.5,'transport-ms':20,'extra-compute-ms':5},
    scenes:[{name:'scene-a',seedOffset:20,options:{distance:5,motion:'stationary'}},{name:'scene-b',options:{distance:8,motion:'fullspeed-reversal'}}],
    metadata:{note:'retain all non-path nested values',values:[0,false,null,'unchanged']},
    variants:[
      {name:'baseline',options:['--health=legacy'],controllerFile:oldController,controllerSources:oldSources,controllerOptions:{sequence:false}},
      {name:'candidate',options:['--health=prior95','--radius-policy=continuous'],controllerFile:oldController,controllerSources:oldSources,controllerOptions:{sequence:true}},
    ]};
  const variants=protocol.variants.map((v,index)=>{
    const artifacts={worker:artifact('fake-worker.exe','NOT AN EXECUTABLE\nfile-only fixture\n'),
      controller:artifact('controller.cjs','throw new Error("CONTROLLER MUST NOT BE LOADED BY PREPARATION");\n// ./lib/helper.cjs and ../shared/helper.cjs\n')};
    for(const d of deps)artifacts[d]=artifact(d,d+' fixture bytes '+(d==='game-tracking.json'?index:0)+'\n');
    artifacts['controller-dependency-0']=artifact('helper.cjs','throw new Error("LOCAL HELPER MUST NOT EXECUTE");\n');
    artifacts['controller-dependency-1']=artifact('helper.cjs','throw new Error("SHARED HELPER MUST NOT EXECUTE");\n');
    return {...v,worker:oldWorker,workerSha256:artifacts.worker.sha256,controllerSha256:artifacts.controller.sha256,
      dependencyHashes:Object.fromEntries(deps.map(d=>[d,artifacts[d].sha256])),artifacts};
  });
  // Deliberately preserve a BOM and CRLF in the original protocol bytes.
  let protocolBytes=Buffer.from('\uFEFF'+JSON.stringify(protocol,null,2).replace(/\n/g,'\r\n')+'\r\n');
  const manifest={schema:'whuga-campaign-manifest-v3',protocolSha256:sha(protocolBytes),variants,startedAt:'2026-12-03T00:00:00.000Z',concurrency:1};
  if(mutate){const replacement=mutate({dir,protocol,manifest,protocolBytes});if(replacement)protocolBytes=replacement;}
  const manifestBytes=Buffer.from(JSON.stringify(manifest,null,2)+'\n');
  write(path.join(dir,'manifest.json'),manifestBytes);write(path.join(dir,'protocol.json'),protocolBytes);
  const record={name,directory:dir,manifestSha256:sha(manifestBytes),protocolSha256:sha(protocolBytes)};
  fixtures.push(record);return {dir,protocol,manifest,record};
}
function unchanged(f){
  equal(fileSha(path.join(f.dir,'manifest.json')),f.record.manifestSha256,'Input manifest bytes changed');
  equal(fileSha(path.join(f.dir,'protocol.json')),f.record.protocolSha256,'Input protocol bytes changed');
}
function stripRuntime(p){
  const x=JSON.parse(JSON.stringify(p));delete x.name;delete x.worker;
  x.variants=x.variants.map(v=>{const y={...v};delete y.worker;delete y.controllerFile;delete y.controllerSources;return y;});return x;
}
function inside(base,file){const relative=path.relative(base,file);return relative!==''&&!path.isAbsolute(relative)&&relative!=='..'&&!relative.startsWith('..'+path.sep);}
function success(name,mutate){
  const f=fixture(name,mutate),out=path.join(root,name,'prepared');
  const result=prepareFrozenCampaignReplay(f.dir,out),prepared=JSON.parse(fs.readFileSync(path.join(out,'protocol.json'),'utf8'));
  equal(prepared.name,f.protocol.name+'-replay','Replay name suffix');
  equal(stripRuntime(prepared),stripRuntime(f.protocol),'All seeds, scenes and non-path parameters retained');
  equal(prepared.seed,789123,'Exact seed');equal(prepared.runs,2,'Exact runs');equal(prepared.shots,3,'Exact shots');
  equal(fileSha(path.join(out,'provenance/manifest.json')),f.record.manifestSha256,'Manifest backup byte parity');
  equal(fileSha(path.join(out,'provenance/protocol.json')),f.record.protocolSha256,'Protocol backup byte parity including BOM/CRLF');
  for(let i=0;i<prepared.variants.length;i++){
    const v=prepared.variants[i],m=f.manifest.variants[i];
    for(const p of [v.worker,v.controllerFile,...v.controllerSources])check(path.isAbsolute(p)&&inside(out,p),'Mapped path must be absolute and within new directory');
    equal(fileSha(v.worker),m.workerSha256,'Worker copied from frozen bytes');
    for(const d of deps)equal(fileSha(path.join(path.dirname(v.worker),d)),m.dependencyHashes[d],'Adjacent dependency SHA');
    equal(fileSha(v.controllerFile),m.controllerSha256,'Controller SHA');
    equal(v.controllerSources.length,2,'Both controller source entries retained');
    v.controllerSources.forEach((p,k)=>equal(fileSha(p),m.artifacts['controller-dependency-'+k].sha256,'Controller source SHA'));
    // Two helper.cjs basenames must not overwrite each other.
    check(v.controllerSources[0]!==v.controllerSources[1],'Distinct helpers retained');
    if(!mutate){
      equal(path.resolve(path.dirname(v.controllerFile),'lib/helper.cjs'),v.controllerSources[0],'Local relative import geometry retained');
      equal(path.resolve(path.dirname(v.controllerFile),'../shared/helper.cjs'),v.controllerSources[1],'Parent relative import geometry retained');
    }
  }
  check(fileSha(path.join(path.dirname(prepared.variants[0].worker),'game-tracking.json'))!==fileSha(path.join(path.dirname(prepared.variants[1].worker),'game-tracking.json')),'Per-variant configs do not collide');
  for(const c of result.copies){check(inside(out,c.destination),'Every destination remains inside prepared directory');equal(fileSha(c.destination),c.sha256,'Every copy SHA');}
  equal(result.newProjectileEmissions,0,'No projectile emissions');equal(result.executedWorkers,0,'No worker execution');
  unchanged(f);cases.push({name,passed:true,kind:'successful-file-preparation',prepared:out,copiedFiles:result.copies.length});return f;
}
function rejected(name,mutate,expected,makeOutput){
  const f=fixture(name,mutate),out=makeOutput?makeOutput(f):path.join(root,name,'prepared');
  let message='';try{prepareFrozenCampaignReplay(f.dir,out);}catch(error){message=String(error.message);}
  check(Boolean(message),'Expected rejection: '+name);check(expected.test(message),'Unexpected rejection reason: '+message);
  unchanged(f);cases.push({name,passed:true,kind:'expected-rejection',message});return {f,out};
}
let result;
try{
  success('success');
  // Lexically hostile old absolute paths are metadata only; normalization must
  // still map them inside the new controller bundle, never write to that path.
  success('old-path-parent-components',({manifest})=>{for(const v of manifest.variants)v.controllerFile='C:\\old-fixture\\..\\..\\outside-label\\controller.cjs';});
  const nonempty=rejected('nonempty-output',null,/empty|overwritten/,f=>{
    const out=path.join(root,'nonempty-output/prepared');write(path.join(out,'keep.txt'),'KEEP EXACTLY\r\n');return out;});
  equal(fs.readFileSync(path.join(nonempty.out,'keep.txt'),'utf8'),'KEEP EXACTLY\r\n','Existing file retained');
  equal(fs.readdirSync(nonempty.out),['keep.txt'],'No files added to nonempty output');
  const tampered=rejected('tampered-artifact',({dir,manifest})=>{
    fs.appendFileSync(path.join(dir,manifest.variants[0].artifacts.worker.path),'TAMPERED\n');
  },/content mismatch/);
  check(!fs.existsSync(tampered.out),'Artifact failure happens before output creation');
  const traversal=rejected('artifact-parent-traversal',({manifest})=>{
    manifest.variants[0].artifacts.worker.path='../outside-marker.bin';
  },/Unexpected artifact layout|Unsafe source path/);
  check(!fs.existsSync(traversal.out),'Traversal failure creates no output');
  rejected('absolute-artifact-path',({manifest})=>{
    manifest.variants[0].artifacts.worker.path='C:\\must-not-write\\escaped.exe';
  },/Unexpected artifact layout|Unsafe source path/);
  const changed=rejected('protocol-byte-tamper',({protocol})=>{
    protocol.seed++;return Buffer.from(JSON.stringify(protocol)+'\n');
  },/protocol does not match/);
  check(!fs.existsSync(changed.out),'Protocol failure creates no output');
  rejected('overlap-original',null,/must not overlap/,f=>f.dir);
  rejected('overlap-child',null,/must not overlap/,f=>path.join(f.dir,'prepared'));
  rejected('overlap-parent',null,/must not overlap/,f=>path.dirname(f.dir));
  rejected('missing-controller-source',({manifest})=>{
    delete manifest.variants[0].artifacts['controller-dependency-1'];
  },/incomplete artifact set/);
  equal(spawnAttempts,0,'No child process API was attempted');
  equal(fileSha(targetFile),targetSourceSha,'Tested tool source unchanged');
  equal(fileSha(__filename),testSourceSha,'Fixture test source unchanged');
  result={schema:'whuga-frozen-replay-preparation-module-check-v1',passed:true,assertions,cases,
    fixtures,tool:targetFile,toolSha256:targetSourceSha,testSourceSha256:testSourceSha,
    newProjectileEmissions:0,executedWorkers:0,childProcessAttempts:spawnAttempts,compiledPrograms:0,
    limitations:['Fake byte fixtures only; no real campaign, EXE, controller, compiler or benchmark was started.',
      'Filesystem symlink/junction traversal was not separately exercised; ordinary artifact traversal and overlap were tested.',
      'Does not prove another OS can run the frozen Windows binaries or that the benchmark repository version matches.']};
}catch(error){
  result={schema:'whuga-frozen-replay-preparation-module-check-v1',passed:false,assertions,cases,fixtures,
    error:error.stack,toolSha256:targetSourceSha,testSourceSha256:testSourceSha,newProjectileEmissions:0,childProcessAttempts:spawnAttempts};
  process.exitCode=1;
}finally{
  for(const [key,value]of Object.entries(childOriginals))child[key]=value;
  fs.writeFileSync(path.join(root,'result.json'),JSON.stringify(result,null,2)+'\n',{flag:'wx'});
  fs.copyFileSync(__filename,path.join(root,'fixture-test-source.cjs'),fs.constants.COPYFILE_EXCL);
  fs.copyFileSync(targetFile,path.join(root,'prepared-tool-source.cjs'),fs.constants.COPYFILE_EXCL);
  console.log(JSON.stringify({passed:result.passed,assertions,cases:cases.length,output:root,newProjectileEmissions:0,childProcessAttempts:spawnAttempts,error:result.error}));
}
