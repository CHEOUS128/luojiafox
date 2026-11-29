'use strict';
// Generate shot-labelled data from the real Game scorer. Complete runs are
// assigned before execution. Test labels never enter fit or penalty selection.
const fs=require('node:fs'),path=require('node:path'),{spawn}=require('node:child_process');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const directory=path.resolve(option('output','hit-calibration-data'));
const worker=path.resolve(option('worker',path.join(__dirname,'../autoaim_bridge/bin/whuga-autoaim-game.exe')));
const selected=option('split','all'),shots=Number(option('shots','100'));
const seedOffset=Number(option('seed-offset','0'));
if(!['train','validation','test','all'].includes(selected))throw Error('Invalid split');
fs.mkdirSync(directory,{recursive:true});
const scenes=[
  [3,'stationary',3],[3,'stationary',8],
  [3,'fullspeed-reversal',3],[3,'fullspeed-reversal',5],[3,'fullspeed-reversal',8],
  [3,'random-reversal',5],[3,'spin',5],[3,'moving-jump',5],
  [4,'fullspeed-reversal',5],[4,'stationary',5],
  [7,'fullspeed-reversal',5],[7,'spin',5],
  [1,'stationary',5],[1,'spin',5]
];
const jobs=[];
for(const [split,delays,baseSeed] of [['train',[0,3,6],8001],['validation',[1,4],8501],['test',[2,5],9001]]){
  if(selected!=='all'&&selected!==split)continue;
  for(let i=0;i<scenes.length;i++)for(const delay of delays){
    const [role,motion,distance]=scenes[i],id=`${split}-${String(i).padStart(2,'0')}-delay${delay}`;
    jobs.push({id,split,role,motion,distance,delay,seed:baseSeed+i*10+delay+seedOffset});
  }
}
let cursor=0;
async function execute(job){
  const stem=path.join(directory,job.id),args=[path.join(__dirname,'HitRateBenchmark.cjs'),
    '--worker='+worker,'--tracking=baseline','--motion-gate','--controller-file='+path.join(__dirname,'../web/aim-control.js'),
    '--motion='+job.motion,'--role='+job.role,'--distance='+job.distance,'--delay-ticks='+job.delay,
    '--shots='+shots,'--runs=1','--seed='+job.seed,'--split='+job.split,'--run-id='+job.id,
    '--directory='+stem,'--report='+stem+'.json','--jsonl='+stem+'.jsonl'];
  const output=fs.openSync(stem+'.log','w');
  try{
    const child=spawn(process.execPath,args,{windowsHide:true,stdio:['ignore',output,output]});
    const code=await new Promise((resolve,reject)=>{child.once('error',reject);child.once('exit',resolve);});
    if(code!==0)throw Error(job.id+' failed; see '+stem+'.log');
    job.status='complete';job.report=stem+'.json';job.jsonl=stem+'.jsonl';
    const report=JSON.parse(fs.readFileSync(job.report,'utf8'));
    job.hits=report.layers.actual.hits;job.shots=report.actualEmitted;
    console.log(JSON.stringify({completed:job.id,hits:job.hits,shots:job.shots}));
  }finally{fs.closeSync(output);}
}
async function queue(){while(cursor<jobs.length){const job=jobs[cursor++];await execute(job);}}
(async()=>{
  await Promise.all([queue(),queue(),queue()]);
  for(const split of ['train','validation','test']){
    const part=jobs.filter(j=>j.split===split);
    if(part.length)fs.writeFileSync(path.join(directory,split+'.jsonl'),part.map(j=>fs.readFileSync(j.jsonl,'utf8')).join(''));
  }
  fs.writeFileSync(path.join(directory,'collection-'+selected+'.json'),JSON.stringify({
    schema:'whuga-calibration-collection-v1',worker,shotsPerRun:shots,
    assumptions:'analytic visible corners; fixed simulated delays; real Game projectile scoring; no GPU or network',jobs},null,2)+'\n');
})().catch(error=>{console.error(error.stack);process.exitCode=1;});
