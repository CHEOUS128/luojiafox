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
    // features[3] already includes the compensated observation age. Take the
    // larger clock, never add the same elapsed time twice.
    const featureAge=quality?.features?.[3];
    const referenceAgeMs=featureAge===undefined?qualityAgeMs:
      finite(featureAge)&&featureAge>=0?Math.max(qualityAgeMs,featureAge*1000):NaN;
    const heatValid=!offline&&finite(player.heat)&&player.heat>=0&&finite(player.heatLimit)&&player.heatLimit>0;
    const ratio=heatValid?clamp(player.heat/player.heatLimit,0,1):0;
    const heatWait=heatValid&&player.fireWaitReason==='heat';
    let reason='disabled',caption='自瞄关闭',referenceScore=null;
    if(assist){
      reason='waiting';caption='等待目标';
      if(offline){reason='offline';caption='连接中断';}
      else if(tracking){
        reason='unavailable';caption='等待参考';
        if(!finite(referenceAgeMs)||referenceAgeMs<0||referenceAgeMs>200||quality?.reason==='stale'){reason='stale';caption='数据过期';}
        // A reference is an error-derived display score. Historical probability
        // validation, bounds and profile IDs do not approve or veto this score.
        else if(quality?.valid===true&&quality.scoreKind==='aim-reference-v1'&&
          finite(quality.referenceScore)&&quality.referenceScore>=0&&quality.referenceScore<=1){
          reason='reference';caption='命中参考';referenceScore=quality.referenceScore;
        }
      }
    }
    return {heatValid,heatRatio:ratio,heatColor:heatColor(ratio),heatWait,
      heatText:heatValid?Math.ceil(player.heat)+' / '+player.heatLimit:'热量 --',
      waitText:heatWait?'冷却等待':player.heatLocked?'异常过热':'',
      referenceScore,referenceAgeMs,referenceText:referenceScore===null?'--':Math.round(referenceScore*100)+'%',reason,caption};
  }
  function create(element,options={}){
    if(!element)throw Error('Reticle telemetry root is missing');
    const heat=element.querySelector('[data-reticle-heat]');
    const heatText=element.querySelector('[data-reticle-heat-text]');
    const wait=element.querySelector('[data-reticle-wait]');
    const caption=element.querySelector('[data-reticle-quality-caption]');
    const probability=element.querySelector('[data-reticle-probability]');
    const bar=element.querySelector('[data-reticle-probability-bar]');
    if(!heat||!heatText||!wait||!caption||!probability||!bar)throw Error('Reticle telemetry markup is incomplete');
    const clock=options.clock||(()=>globalThis.performance.now());
    const schedule=options.setTimeout||((callback,delay)=>globalThis.setTimeout(callback,delay));
    const cancel=options.clearTimeout||(timer=>globalThis.clearTimeout(timer));
    if(typeof clock!=='function'||typeof schedule!=='function'||typeof cancel!=='function')throw Error('Invalid reference display clock');
    let displayed=null,lastAt=null,session=null,timer=null,generation=0;
    // JavaScript owns the smoothing; a CSS width transition would leave an old
    // high bar visible after an immediate loss/session reset.
    bar.style.transition='none';
    function clearReference(reason='waiting',text='等待目标'){
      generation++;if(timer!==null){cancel(timer);timer=null;}
      displayed=null;lastAt=null;session=null;
      probability.textContent='--';bar.style.width='0%';caption.textContent=text;
      element.dataset.qualityState=reason;
    }
    function expireAfter(age,receivedAt){
      generation++;if(timer!==null)cancel(timer);
      const current=generation;
      timer=schedule(()=>{
        if(current!==generation)return;
        timer=null;
        const now=clock();
        if(!finite(now)||now<receivedAt){clearReference('stale','数据过期');return;}
        const elapsedAge=age+now-receivedAt;
        if(elapsedAge>200)clearReference('stale','数据过期');
        else expireAfter(elapsedAge,now);
      },Math.max(1,201-age));
    }
    return {resetReference(){clearReference();},update(input){
      const view=presentation(input);
      const nextSession=typeof input?.referenceSession==='string'?input.referenceSession:null;
      if(nextSession!==session){clearReference();session=nextSession;}
      if(view.referenceScore===null)clearReference(view.reason,view.caption);
      else {
        const now=clock();
        if(!finite(now)){view.referenceScore=null;view.referenceText='--';view.reason='stale';view.caption='数据过期';clearReference(view.reason,view.caption);}
        else {
          if(displayed===null||lastAt===null||now<lastAt)displayed=view.referenceScore;
          else {
            const tau=view.referenceScore>displayed?200:80;
            displayed+=(view.referenceScore-displayed)*(1-Math.exp(-(now-lastAt)/tau));
          }
          lastAt=now;
          view.displayedReferenceScore=displayed;
          view.referenceText=Math.round(displayed*100)+'%';
          expireAfter(view.referenceAgeMs,now);
        }
      }
      heat.style.setProperty('--heat-fill',(view.heatRatio*100)+'%');
      heat.style.setProperty('--heat-color',view.heatColor);
      heat.classList.toggle('heat-unknown',!view.heatValid);
      heat.classList.toggle('heat-waiting',view.heatWait);
      heatText.textContent=view.heatText;wait.textContent=view.waitText;wait.hidden=!view.waitText;
      caption.textContent=view.caption;probability.textContent=view.referenceText;
      bar.style.width=(view.referenceScore===null?0:displayed*100)+'%';
      element.dataset.qualityState=view.reason;
      return view;
    }};
  }
  return {presentation,heatColor,create};
});
