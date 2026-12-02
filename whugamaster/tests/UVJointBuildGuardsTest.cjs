'use strict';
const path=require('node:path'),fs=require('node:fs'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'..'),bridge=path.join(root,'autoaim_bridge');
const output=path.join(root,'开发记录/自瞄研究续作_20261202/uv-joint/build-guards');fs.mkdirSync(output,{recursive:true});
const cache=fs.readFileSync(path.join(bridge,'build-research-uv-joint/CMakeCache.txt'),'utf8');
const cached=k=>{const v=cache.match(new RegExp('^'+k+':[A-Z_]+=(.+)$','m'))?.[1]?.trim();assert.ok(v,k);return v;};
const modes=['INTERCEPT','GEOMETRY','MEASUREMENT','OBSERVATION','UV','UV_IMM','UV_PLATE','PNP_HYPOTHESIS','UV_JOINT'];
const targets=['bin','bin-research-uv','bin-research-uv-imm','bin-research-uv-plate','bin-research-observation'];
const cases=targets.map(runtime=>({name:runtime,modes:['UV_JOINT'],runtime,reason:/must not overwrite|separate/i}));
cases.push({name:'combined-joint-imm',modes:['UV_JOINT','UV_IMM'],runtime:'bin-research-guard-new',reason:/separately|combine/i});
for(const item of cases){
  const args=['-S',bridge,'-B',path.join(bridge,'build-research-uv-joint-guards',item.name),'-G','Ninja',
    '-DCMAKE_CXX_COMPILER='+cached('CMAKE_CXX_COMPILER'),'-DCMAKE_CXX_COMPILER_FORCED=TRUE','-DCMAKE_MAKE_PROGRAM='+cached('CMAKE_MAKE_PROGRAM'),
    ...modes.map(m=>'-DWHUGA_RESEARCH_'+m+'='+(item.modes.includes(m)?'ON':'OFF')),'-DGAME_RUNTIME_DIR='+path.join(bridge,item.runtime)];
  const run=spawnSync('cmake',args,{encoding:'utf8',windowsHide:true});assert.ifError(run.error);
  const text=run.stdout+run.stderr;fs.writeFileSync(path.join(output,item.name+'.log'),text);
  assert.notEqual(run.status,0);assert.match(text,item.reason,'must fail for requested guard, not a missing compiler');
}
const report={schema:'whuga-uv-joint-build-guards-v1',passed:true,checks:cases.length,projectileEmissions:0,cases:cases.map(c=>c.name)};
fs.writeFileSync(path.join(output,'result.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
