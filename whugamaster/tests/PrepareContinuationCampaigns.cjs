'use strict';
// Declare all matrices before their runs. Existing protocol files are immutable.
const fs=require('node:fs'),path=require('node:path');
const folder=path.resolve('开发记录/自瞄研究续作_20261202');
const scene=(name,motion,shooter,distance)=>({name,options:{motion,'shooter-motion':shooter,distance}});
const screen=[scene('target-reversal-5m','fullspeed-reversal','stationary',5),scene('target-reversal-8m','fullspeed-reversal','stationary',8),
  scene('self-lateral-5m','stationary','lateral',5),scene('self-fore-aft-5m','stationary','fore-aft',5)];
const all=[scene('static-3m','stationary','stationary',3),scene('static-5m','stationary','stationary',5),scene('static-8m','stationary','stationary',8),
  ...screen.slice(0,2),scene('spin-5m','spin','stationary',5),...screen.slice(2),scene('self-diagonal-5m','stationary','diagonal',5),
  scene('both-moving-5m','fullspeed-reversal','lateral',5),scene('random-reversal-5m','random-reversal','stationary',5),scene('variable-spin-5m','variable-spin','stationary',5)];
const variant=(name,...options)=>({name,options});
const base={split:'screen',runs:6,shots:100,seed:410001,common:{clock:'measured','noise-pixels':.5,'transport-ms':20},scenes:screen};
const protocols={
  'huber-screen':{...base,worker:'autoaim_bridge/bin-research-observation/whuga-autoaim-game.exe',
    variants:[variant('pixel-mahal','--measurement=pixel','--association=mahalanobis'),variant('pixel-mahal-huber','--measurement=pixel','--association=mahalanobis','--robust=huber')]},
  'imm-screen':{...base,worker:'autoaim_bridge/bin-research-uv-imm/whuga-autoaim-game.exe',
    variants:[variant('uv','--uv=pixel','--motion-model=baseline'),variant('uv-imm','--uv=pixel','--motion-model=imm')]},
  'plate-screen':{...base,worker:'autoaim_bridge/bin-research-uv-plate/whuga-autoaim-game.exe',
    variants:[variant('uv-nearest','--uv=pixel','--plate-choice=nearest'),variant('uv-face','--uv=pixel','--plate-choice=face-on'),variant('uv-observed','--uv=pixel','--plate-choice=observed-visible')]},
  'pnp-screen':{...base,worker:'autoaim_bridge/bin-research-pnp-hypothesis/whuga-autoaim-game.exe',
    variants:[variant('baseline','--pnp-choice=baseline'),variant('pnp-history','--pnp-choice=history')]},
  'plate-clean-guard':{...base,split:'guard-screen',seed:420001,runs:3,shots:50,scenes:all,common:{clock:'measured','noise-pixels':0,'transport-ms':20},
    worker:'autoaim_bridge/bin-research-uv-plate/whuga-autoaim-game.exe',
    variants:[variant('original','--uv=baseline'),variant('uv-nearest','--uv=pixel','--plate-choice=nearest'),variant('uv-face','--uv=pixel','--plate-choice=face-on'),variant('uv-observed','--uv=pixel','--plate-choice=observed-visible')]}
};
for(const [name,protocol]of Object.entries(protocols)){
  const file=path.join(folder,name+'-protocol.json');if(fs.existsSync(file))throw Error('Protocol already exists: '+file);
  fs.writeFileSync(file,JSON.stringify({name,...protocol},null,2)+'\n');
}
console.log(JSON.stringify({protocols:Object.keys(protocols),meaning:'predeclared screening/guard matrices; not automatic final promotion or completed emissions'}));
