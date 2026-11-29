'use strict';

// Presentation only. It neither emits game input nor decides when to fire.
(function(root,factory){
  const api=factory();
  if(typeof module==='object'&&module.exports)module.exports=api;
  else root.WhugaReticleHud=api;
})(typeof globalThis!=='undefined'?globalThis:this,function(){
  const finite=Number.isFinite;
  const clamp=(value,min,max)=>Math.max(min,Math.min(max,value));
  const mix=(a,b,t)=>a.map((v,i)=>Math.round(v+(b[i]-v)*t));
  function heatColor(ratio){
    const white=[232,239,240],orange=[255,159,85],red=[255,85,78];
    const color=ratio<=.7?white:ratio<=.9?mix(white,orange,(ratio-.7)/.2):mix(orange,red,clamp((ratio-.9)/.1,0,1));
    return 'rgb('+color.join(',')+')';
  }
  function presentation({player={},quality=null,qualityAgeMs=Infinity,assist=false,tracking=false,offline=false}={}){
    const heatValid=!offline&&finite(player.heat)&&player.heat>=0&&finite(player.heatLimit)&&player.heatLimit>0;
    const ratio=heatValid?clamp(player.heat/player.heatLimit,0,1):0;
    const heatWait=heatValid&&player.fireWaitReason==='heat';
    let reason='disabled',caption='自瞄关闭',probability=null;
    if(assist){
      reason='waiting';caption='等待目标';
      if(tracking){
        reason='uncalibrated';caption='未标定';
        if(offline||!finite(qualityAgeMs)||qualityAgeMs<0||qualityAgeMs>200){reason='stale';caption='数据过期';}
        else if(quality?.valid&&quality.calibrated===true&&typeof quality.profileId==='string'&&quality.profileId.length&&
          finite(quality.probability)&&quality.probability>=0&&quality.probability<=1){
          reason='calibrated';caption='估计命中';probability=quality.probability;
        }else if(['out_of_domain','outside_calibration'].includes(quality?.reason)){reason='out_of_domain';caption='超出标定范围';}
      }
    }
    return {heatValid,heatRatio:ratio,heatColor:heatColor(ratio),heatWait,
      heatText:heatValid?Math.ceil(player.heat)+' / '+player.heatLimit:'热量 --',
      waitText:heatWait?'冷却等待':player.heatLocked?'异常过热':'',
      probability,probabilityText:probability===null?'--':Math.round(probability*100)+'%',reason,caption};
  }
  function create(element){
    if(!element)throw Error('Reticle telemetry root is missing');
    const heat=element.querySelector('[data-reticle-heat]');
    const heatText=element.querySelector('[data-reticle-heat-text]');
    const wait=element.querySelector('[data-reticle-wait]');
    const caption=element.querySelector('[data-reticle-quality-caption]');
    const probability=element.querySelector('[data-reticle-probability]');
    const bar=element.querySelector('[data-reticle-probability-bar]');
    if(!heat||!heatText||!wait||!caption||!probability||!bar)throw Error('Reticle telemetry markup is incomplete');
    return {update(input){
      const view=presentation(input);
      heat.style.setProperty('--heat-fill',(view.heatRatio*100)+'%');
      heat.style.setProperty('--heat-color',view.heatColor);
      heat.classList.toggle('heat-unknown',!view.heatValid);
      heat.classList.toggle('heat-waiting',view.heatWait);
      heatText.textContent=view.heatText;wait.textContent=view.waitText;wait.hidden=!view.waitText;
      caption.textContent=view.caption;probability.textContent=view.probabilityText;
      bar.style.width=(view.probability===null?0:view.probability*100)+'%';
      element.dataset.qualityState=view.reason;
      return view;
    }};
  }
  return {presentation,heatColor,create};
});
