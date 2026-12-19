'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..'),bridge=path.join(root,'autoaim_bridge');
const out=path.join(root,'开发记录/自瞄研究续作_20261202/build-guards-final');
assert.ok(!fs.existsSync(path.join(out,'result.json')),'Keep previous evidence');fs.mkdirSync(out,{recursive:true});
const modes=['INTERCEPT','GEOMETRY','MEASUREMENT','OBSERVATION','UV','UV_IMM','PNP_HYPOTHESIS','UV_PLATE','UV_JOINT'];
const dirs=['bin-research-intercept-next','bin-research-geometry','bin-research-measurement','bin-research-observation','bin-research-uv','bin-research-uv-imm-v3','bin-research-pnp-hypothesis','bin-research-uv-plate-v2','bin-research-uv-joint'];
const cache=fs.readFileSync(path.join(bridge,'build-research-default-v2/CMakeCache.txt'),'utf8');
const cached=k=>{const v=cache.match(new RegExp('^'+k+':[A-Z_]+=(.+)$','m'))?.[1]?.trim();assert.ok(v,k);return v;};
const cases=modes.flatMap((m,i)=>[
  {name:m.toLowerCase()+'-production',modes:[m],runtime:'BIN',reason:/must not overwrite/i},
  {name:m.toLowerCase()+'-another-candidate',modes:[m],runtime:dirs[(i+1)%dirs.length],reason:/must not overwrite/i},
  {name:m.toLowerCase()+'-combined',modes:[m,modes[(i+1)%modes.length]],runtime:'bin-research-guard-new',reason:/separately|combine/i},
]);
cases.push(...['bin-research-uv-plate','bin-research-uv-imm','bin-research-uv-imm-v2'].map(runtime=>({name:'early-intercept-to-'+runtime,modes:['INTERCEPT'],runtime,reason:/must not overwrite/i})));
for(const c of cases){
  const args=['-S',bridge,'-B',path.join(bridge,'build-research-all-guards',c.name),'-G','Ninja',
    '-DCMAKE_CXX_COMPILER='+cached('CMAKE_CXX_COMPILER'),'-DCMAKE_CXX_COMPILER_FORCED=TRUE',
    '-DCMAKE_MAKE_PROGRAM='+cached('CMAKE_MAKE_PROGRAM'),
    ...modes.map(m=>'-DWHUGA_RESEARCH_'+m+'='+(c.modes.includes(m)?'ON':'OFF')),
    '-DGAME_RUNTIME_DIR='+path.join(bridge,c.runtime)];
  const r=spawnSync('cmake',args,{encoding:'utf8',windowsHide:true});assert.ifError(r.error);
  const log=r.stdout+r.stderr;fs.writeFileSync(path.join(out,c.name+'.log'),log);
  assert.notEqual(r.status,0);assert.match(log,c.reason,'Must reject for intended guard, not missing dependencies');
}
const report={passed:true,checks:cases.length,projectileEmissions:0,cases:cases.map(c=>({name:c.name,passed:true})),
  cmakeSha256:createHash('sha256').update(fs.readFileSync(path.join(bridge,'CMakeLists.txt'))).digest('hex'),
  scope:'Actual CMake configure, nine modes production/cross-family/mixed rejection plus three preserved IMM/E2 runtimes'};
fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
