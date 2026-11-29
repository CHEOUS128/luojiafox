'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const Hud=require('../web/reticle-hud.js');
let checks=0;
const check=(value,message)=>{checks++;assert.ok(value,message);};
const player={heat:60,heatLimit:120,fireWaitReason:'ready',heatLocked:false};
const quality={valid:true,calibrated:true,probability:.78,profileId:'fixture-profile'};
const input={player,quality,assist:true,tracking:true,qualityAgeMs:50};
let view=Hud.presentation(input);
check(view.probabilityText==='78%'&&view.caption==='估计命中','display a calibrated probability only');
check(view.heatRatio===.5&&view.heatColor==='rgb(232,239,240)','low heat is white and proportional');
view=Hud.presentation({...input,player:{...player,heat:114,fireWaitReason:'heat'}});
check(view.heatWait&&view.waitText==='冷却等待'&&view.heatRatio===.95,'heat wait remains separate from aim status');
check(view.probabilityText==='78%','thermal wait does not erase a valid aim result');
check(Hud.heatColor(1)==='rgb(255,85,78)'&&Hud.heatColor(.8)!==Hud.heatColor(.5),'high heat smoothly changes toward red');
for(const extra of [{assist:false},{tracking:false},{qualityAgeMs:201},{offline:true},
  {quality:{...quality,calibrated:false}},{quality:{...quality,profileId:''}},
  {quality:{...quality,valid:false}},{quality:{...quality,probability:NaN}},
  {quality:{...quality,probability:1.1}},{quality:{...quality,probability:null}}]){
  check(Hud.presentation({...input,...extra}).probability===null,'invalid, lost, uncalibrated or old data never reuses a percentage');
}
check(Hud.presentation({...input,quality:{...quality,probability:0}}).probabilityText==='0%','genuine calibrated zero is not missing');
check(Hud.presentation({...input,quality:{...quality,probability:1}}).probabilityText==='100%','genuine calibrated one is not invented');
check(!Hud.presentation({...input,player:{}}).heatValid,'missing heat does not look cold');
check(Hud.presentation({...input,quality:{valid:false,reason:'out_of_domain'}}).caption==='超出标定范围','domain failure is explicit');
check(Hud.presentation({...input,quality:{valid:false,reason:'outside_calibration'}}).caption==='超出标定范围','evaluator domain failure has the same explicit state');
const classes=new Set();
const nodes=Object.fromEntries(['heat','heat-text','wait','quality-caption','probability','probability-bar'].map(name=>[
  '[data-reticle-'+name+']',{style:{setProperty(k,v){this[k]=v;}},classList:{toggle(k,on){if(on)classes.add(k);else classes.delete(k);}},textContent:'',hidden:false}]));
const root={querySelector:s=>nodes[s],dataset:{}};
const widget=Hud.create(root);widget.update(input);
check(nodes['[data-reticle-probability]'].textContent==='78%'&&nodes['[data-reticle-probability-bar]'].style.width==='78%','render real value');
widget.update({...input,qualityAgeMs:250});
check(nodes['[data-reticle-probability]'].textContent==='--'&&nodes['[data-reticle-probability-bar]'].style.width==='0%','stale transition clears both number and bar');
const html=fs.readFileSync(path.join(__dirname,'../web/index.html'),'utf8');
const css=fs.readFileSync(path.join(__dirname,'../web/style.css'),'utf8');
check(html.includes('reticle-telemetry')&&html.includes('/reticle-hud.js'),'production page includes the HUD');
check(css.includes('pointer-events:none')&&css.includes('.heat-side.left')&&css.includes('.heat-side.right'),'two HUD brackets are an input-transparent overlay');
console.log('PASS '+checks+' reticle HUD assertions');
