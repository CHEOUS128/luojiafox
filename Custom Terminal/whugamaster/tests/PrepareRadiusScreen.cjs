'use strict';
const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),out=path.join(root,'开发记录/自瞄总评_20261202');
const old=JSON.parse(fs.readFileSync(path.join(out,'protocols/combinations-uniform-clean-fixed-exploration.json')));
const variants=old.variants.filter(v=>['original','radius'].includes(v.name));
const scene=(name,motion,shooter,distance=5,extra={})=>({name,options:{motion,'shooter-motion':shooter,distance,...extra}});
const weak=[old.scenes[0],old.scenes[1],old.scenes[2],scene('both-moving-5m','fullspeed-reversal','lateral'),scene('random-reversal-5m','random-reversal','stationary')];
const guards=[scene('static-3m','stationary','stationary',3),old.scenes[4],scene('static-8m','stationary','stationary',8),old.scenes[5],old.scenes[3],scene('self-diagonal-5m','stationary','diagonal'),scene('variable-spin-5m','variable-spin','stationary')];
function save(name,seed,scenes,runs,shots,common,split){const p={...old,name,seed,scenes,runs,shots,variants,common:{...old.common,...common},split};const file=path.join(out,'protocols',name+'.json');if(fs.existsSync(file))throw Error('Frozen '+name);fs.writeFileSync(file,JSON.stringify(p,null,2)+'\n');}
save('radius-independent-clean-screen',850001,[...weak,...guards],6,100,{},'screen');
const stress=[
 scene('noise015-target-5m','fullspeed-reversal','stationary',5,{'noise-pixels':.15}),
 scene('noise05-target-5m','fullspeed-reversal','stationary',5,{'noise-pixels':.5}),
 scene('noise015-self-5m','stationary','lateral',5,{'noise-pixels':.15}),
 scene('noise05-self-5m','stationary','lateral',5,{'noise-pixels':.5}),
 scene('latency80-target-5m','fullspeed-reversal','stationary',5,{'transport-ms':80,'transport-jitter-ms':20}),
 scene('latency80-self-5m','stationary','lateral',5,{'transport-ms':80,'transport-jitter-ms':20}),
 scene('drop20-target-5m','fullspeed-reversal','stationary',5,{'drop-rate':.2}),
 scene('occlusion150-target-5m','fullspeed-reversal','stationary',5,{'occlusion-ms':150}),
 scene('focal-plus2-target-5m','fullspeed-reversal','stationary',5,{'focal-scale':1.02}),
 scene('size-minus2-target-5m','fullspeed-reversal','stationary',5,{'size-scale':.98}),
 scene('normal-ideal-self-5m','stationary','lateral',5,{'geometry-mode':'ideal'}),
 scene('normal-front-self-5m','stationary','lateral',5,{'geometry-mode':'public-front'})];
save('radius-robustness-screen',870001,stress,3,50,{},'stress-screen');
save('radius-normal-geometry-screen',890001,[...weak,...guards],3,50,{'geometry-mode':'ideal'},'normal-geometry-screen');
console.log(JSON.stringify({prepared:3,plannedShots:21600,finalConfirmation:false}));
