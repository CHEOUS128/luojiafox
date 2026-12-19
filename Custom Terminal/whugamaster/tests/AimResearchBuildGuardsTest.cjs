'use strict';
const path=require('node:path'),fs=require('node:fs'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'..'),bridge=path.join(root,'autoaim_bridge'),output=path.join(root,'开发记录/自瞄研究_20261202/build-guards');
fs.mkdirSync(output,{recursive:true});
// Only configure-failure guards are under test, not compiler/linker discovery.
// Use the verified prior build's tools so a plain PowerShell launch cannot pass
// merely because Visual Studio's shell environment is absent.
const cache=fs.readFileSync(path.join(bridge,'build-research-measurement/CMakeCache.txt'),'utf8');
const cached=key=>{const value=cache.match(new RegExp('^'+key+':[A-Z_]+=(.+)$','m'))?.[1]?.trim();assert.ok(value,key);return value;};
const modes=['INTERCEPT','GEOMETRY','MEASUREMENT'];
const cases=[...modes.map(mode=>({name:mode.toLowerCase()+'-production',modes:[mode],runtime:path.join(bridge,'BIN'),reason:/must not overwrite|separate/i})),
  {name:'combined-experiments',modes:['INTERCEPT','GEOMETRY'],runtime:path.join(bridge,'bin-research-guard'),reason:/separately|combine/i}];
for(const item of cases) {
  const args=['-S',bridge,'-B',path.join(bridge,'build-research-guards-v2',item.name),'-G','Ninja',
    '-DCMAKE_CXX_COMPILER='+cached('CMAKE_CXX_COMPILER'),'-DCMAKE_CXX_COMPILER_FORCED=TRUE',
    '-DCMAKE_MAKE_PROGRAM='+cached('CMAKE_MAKE_PROGRAM'),
    ...modes.map(mode=>'-DWHUGA_RESEARCH_'+mode+'='+(item.modes.includes(mode)?'ON':'OFF')),'-DGAME_RUNTIME_DIR='+item.runtime];
  const run=spawnSync('cmake',args,{encoding:'utf8',windowsHide:true});assert.ifError(run.error);
  fs.writeFileSync(path.join(output,item.name+'.log'),run.stdout+run.stderr);
  assert.notEqual(run.status,0);assert.match(run.stdout+run.stderr,item.reason,'must fail for intended safety guard, not a missing dependency');
}
const report={schema:'whuga-research-build-guards-v1',passed:true,checks:cases.length,cases:cases.map(c=>c.name)};
fs.writeFileSync(path.join(output,'result.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
