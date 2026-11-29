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
check(Hud.presentation({...input,quality:{...quality,probability:0}}).probabilityText==='<1%','calibrated low endpoint is shown as a bound, not a certainty');
check(Hud.presentation({...input,quality:{...quality,probability:1}}).probabilityText==='>99%','calibrated high endpoint is shown as a bound, not a certainty');
check(Hud.presentation({...input,quality:{...quality,probability:.004950495}}).probabilityText==='<1%','old low plateau does not round to an absolute zero');
check(Hud.presentation({...input,quality:{...quality,probability:.995049505}}).probabilityText==='>99%','old high plateau does not round to an absolute one hundred');
check(Hud.presentation({...input,quality:{...quality,probability:.01}}).probabilityText==='1%'&&Hud.presentation({...input,quality:{...quality,probability:.99}}).probabilityText==='99%','interior endpoints retain numeric percentages');
check(!Hud.presentation({...input,player:{}}).heatValid,'missing heat does not look cold');
check(Hud.presentation({...input,quality:{valid:false,reason:'out_of_domain'}}).caption==='超出标定范围','domain failure is explicit');
check(Hud.presentation({...input,quality:{valid:false,reason:'outside_calibration'}}).caption==='超出标定范围','evaluator domain failure has the same explicit state');
check(Hud.presentation({...input,quality:{valid:true,reason:'insufficient_calibration_support'}}).caption==='样本不足','unsupported data has a short explanation');
check(Hud.presentation({...input,quality:{valid:false,reason:'stale'}}).caption==='数据过期','quality age rejection has a short explanation');
check(Hud.presentation({...input,quality:{valid:false,reason:'outside_input_profile'}}).caption==='输入版本未标定','input-profile mismatch has a short explanation');
check(Hud.presentation({...input,quality:{valid:false,reason:'ambiguous_motion'}}).caption==='运动依据不足','unresolved motion has a short explanation');
check(Hud.presentation({...input,quality:{valid:true,reason:'calibration_rejected'}}).caption==='校验未通过','rejected fitted scores never masquerade as supported probability');
check(Hud.presentation({...input,quality:{valid:true,reason:'outside_physics_profile'}}).caption==='弹丸规则未标定','public physics mismatch remains explicit');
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
