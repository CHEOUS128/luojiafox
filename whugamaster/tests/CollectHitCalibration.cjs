'use strict';
// Generate shot-labelled data from the real Game scorer. Complete runs are
// assigned before execution. Test labels never enter fit or penalty selection.
const fs=require('node:fs'),path=require('node:path'),{spawn}=require('node:child_process');
const {createHash}=require('node:crypto');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const directory=path.resolve(option('output','hit-calibration-data'));
const worker=path.resolve(option('worker',path.join(__dirname,'../autoaim_bridge/bin/whuga-autoaim-game.exe')));
const selected=option('split','all'),shots=Number(option('shots','100'));
const inputContract=option('input-contract','original');
const controller=path.resolve(option('controller-file',path.join(__dirname,'../web/aim-control.js')));
const sourceRoot=path.resolve(__dirname,'..'),sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const sourceFiles=[worker,controller,__filename,path.join(__dirname,'HitRateBenchmark.cjs'),path.join(__dirname,'HitBenchmarkProcess.cs'),path.join(__dirname,'hit-benchmark-clock.cjs'),path.join(sourceRoot,'web/aim-quality.js'),path.join(sourceRoot,'src/Game.cs'),path.join(sourceRoot,'src/SeasonRules.cs'),path.join(sourceRoot,'src/GameSimulation.cs'),path.join(sourceRoot,'simulation-profile.json')].map(file=>({file,sha256:sha(file)}));
const inheritMotion=process.argv.includes('--inherit-motion');
const seedOffset=Number(option('seed-offset','0'));
if(!['train','validation','test','all'].includes(selected))throw Error('Invalid split');
fs.mkdirSync(directory,{recursive:true});
for(const entry of sourceFiles){const relative=path.relative(sourceRoot,entry.file);entry.snapshot=path.join('frozen','source',relative.startsWith('..')?path.basename(entry.file):relative);const destination=path.join(directory,entry.snapshot);fs.mkdirSync(path.dirname(destination),{recursive:true});fs.copyFileSync(entry.file,destination);}
const scenes=[
  [3,'stationary',3,'stationary'],[3,'stationary',8,'stationary'],
  [3,'fullspeed-reversal',3,'stationary'],[3,'fullspeed-reversal',5,'stationary'],[3,'fullspeed-reversal',8,'stationary'],
  [3,'random-reversal',5,'stationary'],[3,'spin',5,'stationary'],[3,'moving-jump',5,'stationary'],
  [3,'stationary',5,'lateral'],[3,'stationary',5,'fore-aft'],[3,'stationary',5,'diagonal'],
  [3,'fullspeed-reversal',5,'lateral'],[3,'spin',5,'lateral'],
  [4,'fullspeed-reversal',5,'stationary'],[4,'stationary',5,'lateral'],
  [7,'fullspeed-reversal',5,'stationary'],[7,'spin',5,'stationary'],[7,'stationary',5,'lateral'],
  [1,'stationary',5,'stationary'],[1,'spin',5,'stationary'],[1,'stationary',5,'lateral']
];
const jobs=[];
for(const [split,delays,baseSeed] of [['train',[0,3,6],20001],['validation',[1,4],30001],['test',[2,5],40001]]){
  if(selected!=='all'&&selected!==split)continue;
  for(let i=0;i<scenes.length;i++)for(const delay of delays){
    const [role,motion,distance,shooterMotion]=scenes[i],id=`${split}-${String(i).padStart(2,'0')}-delay${delay}`;
    jobs.push({id,split,role,motion,distance,shooterMotion,delay,seed:baseSeed+i*100+delay+seedOffset});
  }
}
let cursor=0;
async function execute(job){
  const stem=path.join(directory,job.id),args=[path.join(__dirname,'HitRateBenchmark.cjs'),
    '--worker='+worker,'--tracking=baseline','--motion-gate','--controller-file='+controller,'--input-contract='+inputContract,
    '--motion='+job.motion,'--shooter-motion='+job.shooterMotion,'--role='+job.role,'--distance='+job.distance,'--delay-ticks='+job.delay,
    '--shots='+shots,'--runs=1','--seed='+job.seed,'--split='+job.split,'--run-id='+job.id,
    '--directory='+stem,'--report='+stem+'.json','--jsonl='+stem+'.jsonl'];
  if(inheritMotion)args.push('--inherit-motion');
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
  for(const entry of sourceFiles)if(sha(entry.file)!==entry.sha256)throw Error('Source changed while collecting calibration: '+entry.file);
  for(const split of ['train','validation','test']){
    const part=jobs.filter(j=>j.split===split);
    if(part.length)fs.writeFileSync(path.join(directory,split+'.jsonl'),part.map(j=>fs.readFileSync(j.jsonl,'utf8')).join(''));
  }
  fs.writeFileSync(path.join(directory,'collection-'+selected+'.json'),JSON.stringify({
    schema:'whuga-calibration-collection-v2',worker,controller,inputContract,projectileRule:inheritMotion?'muzzle-relative-with-motion':'world-fixed-no-motion',inheritMotion,sourceFiles,shotsPerRun:shots,
    assumptions:'analytic visible corners; fixed simulated delays; real Game projectile scoring; no GPU or network',jobs},null,2)+'\n');
})().catch(error=>{console.error(error.stack);process.exitCode=1;});
