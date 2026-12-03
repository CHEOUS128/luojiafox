'use strict';
const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),out=path.join(root,'开发记录/自瞄总评_20261202');
const p=JSON.parse(fs.readFileSync(path.join(out,'protocols/radius-independent-clean-screen.json')));
const worker=path.join(process.env.LOCALAPPDATA,'luojiafox/whugamaster/aim-total-20261202/motion-radius-velocity-v1/runtime/whuga-autoaim-game.exe');
const variants=[p.variants[0],{name:'position-continuity',worker,options:['--radius-policy=continuous']},{name:'position-velocity-continuity',worker,options:['--radius-policy=continuous-velocity']}];
function save(name,seed,scenes,noise){const data={...p,name,seed,scenes,runs:2,shots:40,variants,common:{...p.common,'noise-pixels':noise},split:'mechanism-exploration'};const file=path.join(out,'protocols',name+'.json');if(fs.existsSync(file))throw Error('Frozen '+name);fs.writeFileSync(file,JSON.stringify(data,null,2)+'\n');}
const extras=[{name:'role4-reversal-5m',options:{role:4,motion:'fullspeed-reversal','shooter-motion':'stationary',distance:5,'geometry-mode':'ideal'}},{name:'normal-reversal-5m',options:{motion:'fullspeed-reversal','shooter-motion':'stationary',distance:5,'geometry-mode':'ideal'}},{name:'public-front-spin-5m',options:{motion:'spin','shooter-motion':'stationary',distance:5,'geometry-mode':'public-front'}}];
save('velocity-uniform-clean-mechanism-exploration',1100001,[...p.scenes,...extras],0);
const stress=[...p.scenes.slice(0,5),p.scenes[6],p.scenes[8],p.scenes[10]];
save('velocity-uniform-noise015-mechanism-exploration',1120001,stress,.15);
save('velocity-uniform-noise05-mechanism-exploration',1140001,stress,.5);
console.log(JSON.stringify({prepared:3,plannedShots:7440,finalConfirmation:false}));
