'use strict';
// Pre-register new research batches. Never changes a normal-game file.
const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),out=path.join(root,'开发记录/自瞄总评_20261202');
const cache=path.join(process.env.LOCALAPPDATA,'luojiafox/whugamaster/aim-total-20261202');
const read=n=>JSON.parse(fs.readFileSync(path.join(out,'protocols',n+'.json')));
const template=read('radius-uv-uniform-clean-fixed-exploration');
const worker=(family,dir='bin')=>path.join(cache,family,dir,'whuga-autoaim-game.exe');
const production=path.join(root,'autoaim_bridge/bin/whuga-autoaim-game.exe');
const combo=worker('combo-v1'),native=worker('native-combo-v1'),dual=worker('motion-dual-v2','runtime');
const v=(name,options=[],w=combo)=>({name,options,worker:w});
function save(name,seed,variants,{noise=0,runs=2,shots=40,scenes=template.scenes,common={},split='exploration'}={}){
 const p={name,split,runs,shots,seed,common:{...template.common,'noise-pixels':noise,...common},scenes,worker:production,variants};
 const file=path.join(out,'protocols',name+'.json');if(fs.existsSync(file))throw Error('Already frozen '+file);
 fs.writeFileSync(file,JSON.stringify(p,null,2)+'\n');console.log(name);
}
const combinations=[v('original',[],production),v('radius',['--radius-policy=continuous']),v('direct',['--planner-output=direct']),v('radius-direct',['--radius-policy=continuous','--planner-output=direct']),v('radius-hysteresis',['--radius-policy=continuous','--planner-plate=hysteresis']),v('native',[],native),v('native-radius',['--radius-policy=continuous'],native),v('native-radius-direct',['--radius-policy=continuous','--planner-output=direct'],native)];
save('combinations-uniform-clean-fixed-exploration',800001,combinations);
save('combinations-uniform-noisy-fixed-exploration',810001,combinations,{noise:.5});
const branches=['always-car','always-plate','likelihood-switch'].map(n=>v(n,['--prediction-model='+n,'--health=legacy'],dual));
save('dual-uniform-clean-fixed-exploration',820001,branches);
save('dual-uniform-noisy-fixed-exploration',830001,branches,{noise:.5});
// Measured is a separate timing check; CPU cost affects availability here.
const old=read('legacy-candidates-uniform-clean-fixed-exploration');
save('timing-uniform-measured',840001,[old.variants[0],old.variants.find(v=>v.name==='sqpnp'),old.variants.find(v=>v.name==='bounded-yaw'),v('direct',['--planner-output=direct']),old.variants.find(v=>v.name==='uv')],{runs:4,shots:40,scenes:[template.scenes[0],template.scenes[4],template.scenes[5]],common:{clock:'measured','extra-compute-ms':0},split:'timing-check'});
