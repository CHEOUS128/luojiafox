'use strict';
// Freeze actual worker source bytes before this candidate build; verify again
// after compilation. This is an over-approximation of candidate C++ includes,
// not a claim that copied, unused detector sources were compiled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..'),bridge=path.join(root,'autoaim_bridge');
const directory=path.join(root,'开发记录/自瞄研究续作_20261202/uv-joint/final-build-source');
const manifestFile=path.join(directory,'manifest.json');
const sha=body=>createHash('sha256').update(body).digest('hex');
function walk(folder){return fs.readdirSync(folder,{withFileTypes:true}).flatMap(e=>e.isDirectory()?walk(path.join(folder,e.name)):[path.join(folder,e.name)]);}
const files=fs.readdirSync(bridge).filter(f=>/\.(hpp|cpp|inc|cmake)$/.test(f)||f==='CMakeLists.txt'||f==='build-research-uv-joint.cmd').map(f=>path.join(bridge,f))
  .concat(walk(path.join(bridge,'vendor/luojiafox_autoaim')).filter(f=>/\.(hpp|cpp|h|yaml)$/.test(f)))
  .concat([path.join(bridge,'tests/uv_joint_model_test.cpp')]);
const dependencies=['_deps/eigen-3.4.0/Eigen/Core','_deps/eigen-3.4.0/Eigen/src/Core/util/Macros.h',
  'bin-research-uv-joint/opencv_world4120.dll','bin-research-uv-joint/planner-standard3.yaml',
  'bin-research-uv-joint/game-tracking.json','bin-research-uv-joint/hit-calibration.json'];
if(process.argv.includes('--capture')){
  assert.ok(!fs.existsSync(manifestFile),'do not overwrite a frozen build source manifest');fs.mkdirSync(directory,{recursive:true});
  const entries=files.map(f=>{const bytes=fs.readFileSync(f),name=path.relative(root,f),target=path.join(directory,'files',name);
    fs.mkdirSync(path.dirname(target),{recursive:true});fs.writeFileSync(target,bytes);return {path:name,sha256:sha(bytes),bytes:bytes.length};});
  const manifest={schema:'whuga-uv-joint-build-source-v1',capturedAt:new Date().toISOString(),status:'captured-before-build',files:entries,
    dependencyHashReferences:dependencies.map(p=>({path:'autoaim_bridge/'+p,sha256:sha(fs.readFileSync(path.join(bridge,p)))})),
    scope:'Actual copied bridge/vendor source bytes before compile; dependencies referenced by hash, not a full hermetic compiler toolchain archive.'};
  fs.writeFileSync(manifestFile,JSON.stringify(manifest,null,2)+'\n');console.log(JSON.stringify({captured:entries.length,status:manifest.status}));
}else if(process.argv.includes('--verify')){
  const m=JSON.parse(fs.readFileSync(manifestFile,'utf8'));
  for(const f of m.files){assert.equal(sha(fs.readFileSync(path.join(root,f.path))),f.sha256,'source changed during build: '+f.path);
    assert.equal(sha(fs.readFileSync(path.join(directory,'files',f.path))),f.sha256,'frozen byte mismatch');}
  for(const f of m.dependencyHashReferences)assert.equal(sha(fs.readFileSync(path.join(root,f.path))),f.sha256,'dependency changed');
  const executable=path.join(bridge,'bin-research-uv-joint/whuga-autoaim-game.exe');
  m.status='source-unchanged-after-build';m.verifiedAt=new Date().toISOString();m.workerSha256=sha(fs.readFileSync(executable));
  m.modelTestSha256=sha(fs.readFileSync(path.join(bridge,'build-research-uv-joint/whuga-uv-joint-model-test.exe')));
  fs.writeFileSync(manifestFile,JSON.stringify(m,null,2)+'\n');console.log(JSON.stringify({verified:m.files.length,status:m.status,workerSha256:m.workerSha256}));
}else throw Error('Use --capture before compilation, --verify after compilation.');
