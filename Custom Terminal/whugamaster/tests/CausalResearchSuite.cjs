'use strict';
const fs=require('node:fs'),path=require('node:path'),{spawn}=require('node:child_process'),{createHash}=require('node:crypto');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const output=path.resolve(option('output','开发记录/自瞄研究_20261202/screen-intercept'));
const worker=path.resolve(option('worker','autoaim_bridge/bin-research-intercept/whuga-autoaim-game.exe'));
const shots=Number(option('shots','100')),runs=Number(option('runs','6')),seed=Number(option('seed','200001'));
const clock=option('clock','fixed'),noise=option('noise-pixels','.5'),transport=option('transport-ms','20');
const family=option('family','intercept');if(!['intercept','pnp','measurement'].includes(family))throw Error('Unknown experiment family');
const variants=option('variants',family==='pnp'?'baseline,sqpnp':family==='measurement'?'baseline,scaled':'baseline,iterative').split(',');
const allScenes=[['target-reversal-5m','fullspeed-reversal','stationary',5],['target-reversal-8m','fullspeed-reversal','stationary',8],
  ['self-lateral-5m','stationary','lateral',5],['self-fore-aft-5m','stationary','fore-aft',5],
  ['static-3m','stationary','stationary',3],['static-5m','stationary','stationary',5],['static-8m','stationary','stationary',8],
  ['spin-5m','spin','stationary',5],['self-diagonal-5m','stationary','diagonal',5],['both-moving-5m','fullspeed-reversal','lateral',5],
  ['random-reversal-5m','random-reversal','stationary',5]];
const selection=option('scenes','screen'),names=selection.split(',');
const scenes=selection==='screen'?allScenes.slice(0,4):selection==='all'?allScenes:allScenes.filter(x=>names.includes(x[0]));
if(!scenes.length||!Number.isInteger(runs)||runs<1||runs>100)throw Error('Invalid suite selection');
fs.mkdirSync(output,{recursive:true});const jobs=[];
async function run(args,log) {
  const fd=fs.openSync(log,'w');try{const child=spawn(process.execPath,args,{windowsHide:true,stdio:['ignore',fd,fd]});
    const code=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',resolve);});if(code!==0)throw Error('Run failed: '+log);
  }finally{fs.closeSync(fd);}
}
async function main(){
  const workerHash=createHash('sha256').update(fs.readFileSync(worker)).digest('hex');
  fs.writeFileSync(path.join(output,'protocol.json'),JSON.stringify({family,shots,runs,seed,clock,noise,transport,variants,scenes,
    worker,workerHash,concurrency:1,split:option('split','screen'),meaning:'paired scripts; variant order alternates; no promotion from screening'},null,2));
  for(let sceneIndex=0;sceneIndex<scenes.length;sceneIndex++)for(let runIndex=0;runIndex<runs;runIndex++) {
    const [id,motion,shooter,distance]=scenes[sceneIndex],runSeed=seed+sceneIndex*1000+runIndex;
    for(const variant of runIndex%2?variants.slice().reverse():variants) {
      const name=`${id}-${runSeed}-${variant}`,directory=path.join(output,name);
      const extra=family==='measurement'?['--measurement-position-sigma='+option('measurement-position-sigma','.05'),
        '--measurement-yaw-sigma-deg='+option('measurement-yaw-sigma-deg','5')]:[];
      await run([path.join(__dirname,'CausalHitBenchmark.cjs'),'--worker='+worker,'--'+family+'='+variant,'--clock='+clock,...extra,
        '--shots='+shots,'--seed='+runSeed,'--motion='+motion,'--shooter-motion='+shooter,'--distance='+distance,
        '--noise-pixels='+noise,'--transport-ms='+transport,'--output='+directory,'--run-id='+id,'--split='+option('split','screen')],path.join(output,name+'.log'));
      const r=JSON.parse(fs.readFileSync(path.join(directory,'report.json')));jobs.push({scene:id,seed:runSeed,variant,hits:r.hits,shots:r.actualEmitted,
        hitRate:r.hitRate,rpcP95:r.timing.rpcMs.p95,ageP95:r.timing.captureToApplyMs.p95,report:path.relative(output,path.join(directory,'report.json'))});
      console.log(JSON.stringify(jobs[jobs.length-1]));fs.writeFileSync(path.join(output,'runs.json'),JSON.stringify(jobs,null,2));
    }
  }
  if(createHash('sha256').update(fs.readFileSync(worker)).digest('hex')!==workerHash)throw Error('Worker changed during suite');
  const totals=scenes.map(([scene])=>({scene,variants:Object.fromEntries(variants.map(variant=>{
    const selected=jobs.filter(j=>j.scene===scene&&j.variant===variant),hits=selected.reduce((s,j)=>s+j.hits,0),n=selected.reduce((s,j)=>s+j.shots,0);
    return [variant,{hits,shots:n,hitRate:hits/n}];}))}));
  const result={schema:'whuga-causal-screen-v1',promotion:false,totals,runs:jobs};
  fs.writeFileSync(path.join(output,'summary.json'),JSON.stringify(result,null,2)+'\n');
  const csv=['scene,seed,variant,hits,shots,hitRate,rpcP95,ageP95',...jobs.map(j=>[j.scene,j.seed,j.variant,j.hits,j.shots,j.hitRate,j.rpcP95,j.ageP95].join(','))].join('\n')+'\n';
  fs.writeFileSync(path.join(output,'runs.csv'),csv);console.log(JSON.stringify({totals}));
}
main().catch(error=>{console.error(error.stack);process.exitCode=1;});
