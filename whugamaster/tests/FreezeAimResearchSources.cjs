'use strict';
const fs=require('node:fs'),path=require('node:path'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..'),directory=path.resolve(process.argv[2]||path.join(root,'开发记录/自瞄研究_20261202'));
const out=path.join(directory,'harness-source-revisions');fs.mkdirSync(out,{recursive:true});
const hash=text=>createHash('sha256').update(text).digest('hex');
const candidates=new Map();
function add(relative,body){const digest=hash(body);if(!candidates.has(digest)){const target=path.join(out,digest,path.basename(relative));
  fs.mkdirSync(path.dirname(target),{recursive:true});fs.writeFileSync(target,body);candidates.set(digest,{source:relative,snapshot:path.relative(directory,target),sha256:digest});}}
const current=fs.readFileSync(path.join(root,'tests/CausalHitBenchmark.cjs'),'utf8');
const noMeasurement=current.replace(/  intercept:option\('intercept'.*?  split:option\('split','screen'\),runId:option\('run-id','research'\),/s,
  "  intercept:option('intercept','baseline'),pnp:option('pnp','baseline'),split:option('split','screen'),runId:option('run-id','research'),")
  .replace("assert.ok(['baseline','scaled'].includes(config.measurement));\n",'')
  .replace(/  if\(config.measurement[^\n]*\n    '--measurement-position-sigma='[^\n]*\n/,'');
const noPnp=noMeasurement.replace("intercept:option('intercept','baseline'),pnp:option('pnp','baseline'),", "intercept:option('intercept','baseline'),")
  .replace("assert.ok(['baseline','sqpnp'].includes(config.pnp));\n",'')
  .replace(/  if\(config.pnp[^\n]*\n/,'')
  .replace(/const sourceFiles=\[.*?const sourceHashes=/s,
    "const sourceFiles=['src/Game.cs','src/GameSimulation.cs','src/GameShotTelemetry.cs','simulation-profile.json','web/aim-control.js',\n"+
    "  'tests/CausalHitBenchmark.cjs','tests/aim-research-clock.cjs','tests/aim-research-runtime.cjs','tests/HitBenchmarkProcess.cs'];\nconst sourceHashes=");
const beforeErrors=noPnp.replace("rpc(workerExe,workerArgs,{allowError:true})","rpc(workerExe,workerArgs)")
  .replace("if(response.status==='error')errors.push({frameId:packet.seq,time:packet.time,error:response.error});","assert.notEqual(response.status,'error');")
  .replace('workerErrors:errors.length,','');
const beforeCanonical=beforeErrors.replace("const {canonicalObservation}=require('./aim-research-contract.cjs');\n",'')
  .replace('const packet=canonicalObservation(item.packet);','const packet=item.packet;');
const beforeLag=beforeCanonical.replace('rpcTimes=[],ages=[],physicsLag=[],errors=[];','rpcTimes=[],ages=[],errors=[];')
  .replace('        physicsLag.push(Math.max(0,performance.now()-wallStart.value-t*1000));\n','')
  .replace(",['physicsWallLagMs',physicsLag]",'');
for(const body of [current,noMeasurement,noPnp,beforeErrors,beforeCanonical,beforeLag]) {
  add('tests/CausalHitBenchmark.cjs',body);
  add('tests/CausalHitBenchmark.cjs',body.replace('{createHash,randomBytes}', '{createHash}')
    .replace("  // Session identity carries no scene name, seed, role or movement information.\n  const session=randomBytes(16).toString('hex');",
      "  const session=createHash('sha256').update(runId).digest('hex').slice(0,32);"));
}
for(const relative of ['tests/aim-research-clock.cjs','tests/aim-research-runtime.cjs','tests/aim-research-contract.cjs',
  'tests/CausalResearchSuite.cjs','tests/CompareCausalResearch.cjs','tests/HitBenchmarkProcess.cs','autoaim_bridge/tests/game-body-geometry.cjs',
  ...['ArcadeBody','ArenaTerrain','Game','GameSimulation','SeasonRules','VehicleContact','GamePings','CupProps','CupBattle','GameShotTelemetry'].map(x=>'src/'+x+'.cs'),
  'web/aim-control.js','simulation-profile.json']) {
  const body=fs.readFileSync(path.join(root,relative));add(relative,body);
  if(relative==='tests/aim-research-clock.cjs')add(relative,body.toString().replace('    this.active.packet=packet;\n',''));
  if(relative==='tests/aim-research-runtime.cjs')add(relative,body.toString()
    .replace('function rpc(executable,args=[],{allowError=false}={})','function rpc(executable,args=[])')
    .replace('if(response.error&&!allowError)','if(response.error)'));
}
function walk(folder){return fs.readdirSync(folder,{withFileTypes:true}).flatMap(item=>item.isDirectory()?walk(path.join(folder,item.name)):[path.join(folder,item.name)]);}
const reports=walk(directory).filter(file=>file.endsWith('report.json')&&!file.includes('harness-source-revisions'));
const checks=[];for(const file of reports){const report=JSON.parse(fs.readFileSync(file,'utf8'));if(!report.sourceHashes)continue;
  const missing=Object.entries(report.sourceHashes).filter(([name,digest])=>!candidates.has(digest)).map(([name,digest])=>({name,sha256:digest}));
  checks.push({report:path.relative(directory,file),matched:missing.length===0,missing});}
const manifest={schema:'whuga-harness-source-revisions-v1',note:'Historical text revisions reconstructed only where exact recorded SHA256 matches; unmatched sources are explicitly listed, never claimed frozen.',
  snapshots:[...candidates.values()],checks};
fs.writeFileSync(path.join(directory,'harness-source-index.json'),JSON.stringify(manifest,null,2)+'\n');
console.log(JSON.stringify({snapshots:candidates.size,reports:checks.length,unmatched:checks.filter(c=>!c.matched).map(c=>({report:c.report,missing:c.missing}))}));
