'use strict';
const fs=require('node:fs'),path=require('node:path');
const folder=path.resolve('开发记录/自瞄研究续作_20261202'),v=(name,...options)=>({name,options});
const screen=JSON.parse(fs.readFileSync(path.join(folder,'imm-screen-protocol.json')));
const matrices={
  'joint-screen':{...screen,name:'joint-screen',worker:'autoaim_bridge/bin-research-uv-joint/whuga-autoaim-game.exe',
    variants:[v('uv','--uv=pixel'),v('uv-joint','--uv=pixel','--uv-joint=stacked'),v('uv-schmidt','--uv=pixel','--uv-geometry=schmidt'),v('uv-joint-schmidt','--uv=pixel','--uv-joint=stacked','--uv-geometry=schmidt')]},
  'uv-sigma-exploration':{...screen,name:'uv-sigma-exploration',split:'parameter-exploration',seed:430001,runs:3,shots:50,
    worker:'autoaim_bridge/bin-research-uv/whuga-autoaim-game.exe',
    variants:[v('uv075','--uv=pixel','--uv-sigma-pixels=.75'),v('uv005','--uv=pixel','--uv-sigma-pixels=.05'),v('uv025','--uv=pixel','--uv-sigma-pixels=.25'),v('uv05','--uv=pixel','--uv-sigma-pixels=.5')],
    scenes:[...['noisy','clean'].flatMap((kind,k)=>[
      {name:kind+'-reversal',seedOffset:0,options:{motion:'fullspeed-reversal','shooter-motion':'stationary',distance:5,'noise-pixels':k?0:.5}},
      {name:kind+'-radial',seedOffset:1000,options:{motion:'stationary','shooter-motion':'fore-aft',distance:5,'noise-pixels':k?0:.5}},
      {name:kind+'-spin',seedOffset:2000,options:{motion:'spin','shooter-motion':'stationary',distance:5,'noise-pixels':k?0:.5}}
    ])]},
  'sensor-pressure':{...screen,name:'sensor-pressure',split:'sensitivity',seed:440001,runs:2,shots:30,
    worker:'autoaim_bridge/bin-research-uv/whuga-autoaim-game.exe',
    variants:[v('original','--uv=baseline'),v('uv','--uv=pixel')],
    common:{...screen.common,motion:'fullspeed-reversal','shooter-motion':'stationary',distance:5},
    scenes:Object.entries({nominal:{},'1080p':{'camera-scale':3},'focal-minus3':{'focal-scale':.97},'focal-plus3':{'focal-scale':1.03},
      'size-minus5':{'size-scale':.95},'size-plus5':{'size-scale':1.05},'pose-bias':{'pose-yaw-bias':.01},
      'pixel-noise1':{'noise-pixels':1},'board-correlated':{'correlated-pixels':.5},'one-point-outlier':{'outlier-pixels':2},
      'drop15':{'drop-rate':.15},'occlusion100':{'occlusion-ms':100},'occlusion300':{'occlusion-ms':300},'occlusion600':{'occlusion-ms':600},
      'jitter100':{'transport-jitter-ms':100},'nominal-size-all-faces':{'geometry-mode':'public-front'},'extra-compute100':{'extra-compute-ms':100},'30hz':{'observation-ticks':2}})
      .map(([name,options])=>({name,seedOffset:0,options}))}
};
for(const [name,protocol]of Object.entries(matrices)){
  const file=path.join(folder,name+'-protocol.json');if(fs.existsSync(file))throw Error('Existing protocol '+file);
  fs.writeFileSync(file,JSON.stringify(protocol,null,2)+'\n');
}
console.log(JSON.stringify({protocols:Object.keys(matrices),note:'Fixed public sigma per variant, no injected noise supplied to algorithm; paired seed offsets isolate sensor perturbations. Not final confirmation.'}));
