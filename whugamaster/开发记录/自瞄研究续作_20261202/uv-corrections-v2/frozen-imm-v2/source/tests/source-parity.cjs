'use strict';
// Replay existing meaningful tests through BOTH executables; ignore only added
// diagnostics and wall-time measurement. This does not feed target truth.
const assert=require('node:assert/strict');
const path=require('node:path');
const cp=require('node:child_process');
const execute=cp.spawnSync;
const baseline=path.resolve(process.argv[2]||'autoaim_bridge/bin/whuga-autoaim-game.exe');
const candidate=path.resolve(process.argv[3]||'autoaim_bridge/bin/whuga-autoaim-game.exe');
assert.notEqual(baseline,candidate,'supply previous v4 and independent v5 executables');
let checked=0;
const fields=['status','valid','seq','time','coordinateFrame','predictionApplied','matchedThisFrame',
  'lastMatchAge','controlEligible','yaw','pitch','position','center','velocity','number','selectedArmor',
  'armors','yawRate','pitchRate','predictedTargetYaw','predictedTargetPitch','flightTime','planControl'];
cp.spawnSync=function(command,args,options){
  if(path.resolve(command)!==candidate)return execute(command,args,options);
  if(!Array.isArray(args)){options=args;args=[];}
  const before=execute(baseline,[],options),after=execute(candidate,['--tracking=baseline','--no-motion-gate'],options);
  assert.equal(before.status,0,before.stderr);assert.equal(after.status,0,after.stderr);
  const decode=result=>result.stdout.toString('utf8').trim().split(/\r?\n/).map(line=>JSON.parse(line));
  const a=decode(before),b=decode(after);assert.equal(a.length,b.length);
  for(let i=0;i<a.length;i++)for(const key of fields){
    assert.deepEqual(b[i][key],a[i][key],`frame ${i}, ${key}: baseline copy changed`);checked++;
  }
  return after;
};
process.env.WHUGA_WORKER_EXE=candidate;
for(const name of ['game-pose.cjs','game-tracking.cjs','game-prediction.cjs'])require('./'+name);
console.log(`PASS independent snapshot/v4 parity: ${checked} field comparisons`);
