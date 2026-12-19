// Same online definition for the browser HUD and emitted-shot calibration.
// Only observations and the player's current view enter this module.
(function(root,factory){
  const api=factory();
  if(typeof module==='object'&&module.exports)module.exports=api;
  else root.WhugaAimQuality=api;
})(typeof globalThis!=='undefined'?globalThis:this,function(){
  'use strict';
  const names=['uncertaintyNorm','aimYawNorm','aimPitchNorm','observationAge','innovationNorm','switchRecency','speedFlightNorm','turnRateAbs'];
  const finite=n=>typeof n==='number'&&Number.isFinite(n);
  const wrap=x=>Math.atan2(Math.sin(x),Math.cos(x));
  const scoreKind='aim-reference-v1';
  const noReference=referenceReason=>({referenceScore:null,scoreKind,referenceComponents:null,referenceReason});
  // A display reference, not a calibrated hit probability. Features[1/2] must
  // describe the evaluated view. Features[3] and futureSeconds precede the
  // additional display age; saved evaluated features can instead pass age=0
  // with futureSeconds=flightTime+features[3]. Neither path adds age twice.
  function referenceScore(features,futureSeconds,ageSeconds=0){
    if(!Array.isArray(features)||features.length!==names.length||!features.every(finite))
      return noReference('invalid_features');
    if(!finite(futureSeconds)||futureSeconds<0||!finite(ageSeconds)||ageSeconds<0||features[3]<0)
      return noReference('invalid_time');
    if(features[3]+ageSeconds>.2)return noReference('stale');
    if(features[1]<0||features[2]<0||features[6]<0)return noReference('invalid_features');
    const e=Math.max(0,Math.hypot(features[1],features[2])-.05)/.95;
    const m=features[6],phi=Math.abs(features[7])*(futureSeconds+ageSeconds);
    if(![e,m,phi].every(finite))return noReference('non_finite');
    return {referenceScore:1/(1+.5*e*e+.02*m*m+.4*phi*phi),scoreKind,
      referenceComponents:{e,m,phi},referenceReason:'ready'};
  }
  const empty=reason=>({valid:false,calibrated:false,probability:null,level:'unknown',reason,
    featureNames:names.slice(),features:null,profileId:null,...noReference(reason)});
  function evaluate(basis,view){
    if(!basis||basis.valid!==true)return empty(basis?.reason||'unavailable');
    const originalInputs=basis.domain==='whugamaster-original-input-v2';
    if(originalInputs&&basis.inputProfile!=='competition-observation-v1')return empty('outside_input_profile');
    if(!view||!finite(view.yaw)||!finite(view.pitch)||!finite(view.ageSeconds??0)||(view.ageSeconds??0)<0)
      return empty('invalid_view');
    if(!Array.isArray(basis.featureNames)||basis.featureNames.join('|')!==names.join('|')||
       !Array.isArray(basis.features)||basis.features.length!==names.length||!basis.features.every(finite))
      return empty('feature_schema');
    for(const key of ['referenceYaw','referencePitch','distance','panelWidth','panelHeight'])
      if(!finite(basis[key]))return empty('invalid_geometry');
    if(basis.distance<=0||basis.panelWidth<=0||basis.panelHeight<=0)return empty('invalid_geometry');
    const age=view.ageSeconds??0,features=basis.features.slice();
    if(features[3]<0)return empty('invalid_time');
    if(features[3]+age>.2)return empty('stale');
    const extra=Math.min(age,.12);
    const yaw=basis.referenceYaw+(finite(basis.referenceYawRate)?basis.referenceYawRate*extra:0);
    const pitch=basis.referencePitch+(finite(basis.referencePitchRate)?basis.referencePitchRate*extra:0);
    const dyaw=wrap(view.yaw-yaw),dpitch=view.pitch-pitch;
    if(Math.abs(dyaw)>=Math.PI/2||Math.abs(dpitch)>=Math.PI/2)return empty('outside_view');
    features[1]=Math.abs(Math.tan(dyaw))*basis.distance/(basis.panelWidth/2);
    features[2]=Math.abs(Math.tan(dpitch))*basis.distance/(basis.panelHeight/2);
    if(!features.every(finite))return empty('non_finite');
    const reference=referenceScore(features,basis.futureSeconds,age);
    features[3]+=age;
    const margin=Math.max(features[1],features[2])+Math.max(0,features[0]);
    const result={valid:true,calibrated:false,probability:null,level:margin<.35?'high':margin<1?'medium':'low',
      reason:'uncalibrated',featureNames:names.slice(),features,profileId:null,...reference,
      domain:basis.domain,targetNumber:basis.targetNumber,projectileSpeed:basis.projectileSpeed,gravity:basis.gravity,
      trackingMode:basis.trackingMode,workerBuild:basis.workerBuild,motionGate:basis.motionGate,inputProfile:basis.inputProfile,
      projectileRule:view.projectileRule};
    const model=basis.calibration;
    if(!model||model.schema!=='whuga-hit-calibration-v1')return result;
    if(model.validated!==true)return {...result,reason:Array.isArray(model.rejectionReasons)&&model.rejectionReasons.length?'calibration_rejected':'uncalibrated'};
    const conditions=model.conditions;
    if(originalInputs&&(!conditions||conditions.inputProfile!==basis.inputProfile||
       !finite(model.sampleCount)||model.sampleCount<100))return {...result,reason:'outside_input_profile'};
    if(originalInputs&&(!['world-fixed-no-motion','muzzle-relative-with-motion'].includes(view.projectileRule)||
       conditions.projectileRule!==view.projectileRule))return {...result,reason:'outside_physics_profile'};
    if(!conditions||conditions.domain!==basis.domain||!Array.isArray(conditions.targetNumbers)||
       !conditions.targetNumbers.includes(basis.targetNumber)||!finite(basis.projectileSpeed)||!finite(basis.gravity)||
       !finite(conditions.speed)||!finite(conditions.gravity)||
       Math.abs(conditions.speed-basis.projectileSpeed)>1e-9||Math.abs(conditions.gravity-basis.gravity)>1e-9||
       ['trackingMode','workerBuild','motionGate','inputProfile'].some(k=>Object.hasOwn(conditions,k)&&conditions[k]!==basis[k]))
      return {...result,reason:'outside_calibration'};
    const vectors=['mean','scale','coefficients','bounds'];
    if(!Array.isArray(model.featureNames)||model.featureNames.join('|')!==names.join('|')||
       !finite(model.intercept)||vectors.some(k=>!Array.isArray(model[k])||model[k].length!==names.length))
      return {...result,reason:'invalid_calibration'};
    let linear=model.intercept;
    for(let i=0;i<names.length;i++){
      const limits=model.bounds[i];
      if(!finite(model.mean[i])||!finite(model.scale[i])||model.scale[i]<=0||!finite(model.coefficients[i])||
         !Array.isArray(limits)||limits.length!==2||!limits.every(finite)||limits[0]>limits[1])
        return {...result,reason:'invalid_calibration'};
      if(features[i]<limits[0]-1e-9||features[i]>limits[1]+1e-9)return {...result,reason:'outside_calibration'};
      linear+=model.coefficients[i]*(features[i]-model.mean[i])/model.scale[i];
    }
    let probability=1/(1+Math.exp(-Math.max(-40,Math.min(40,linear))));
    if(Object.hasOwn(model,'calibrationPoints')){
      const points=model.calibrationPoints;
      if(!Array.isArray(points)||points.length<2||points.some((p,i)=>!Array.isArray(p)||p.length!==2||
        !p.every(finite)||p[0]<0||p[0]>1||p[1]<0||p[1]>1||i>0&&(p[0]<=points[i-1][0]||p[1]<points[i-1][1])))
        return {...result,reason:'invalid_calibration'};
      if(probability<=points[0][0])probability=points[0][1];
      else if(probability>=points[points.length-1][0])probability=points[points.length-1][1];
      else for(let i=1;i<points.length;i++)if(probability<=points[i][0]){
        const a=points[i-1],b=points[i];probability=a[1]+(b[1]-a[1])*(probability-a[0])/(b[0]-a[0]);break;
      }
    }
    if(Object.hasOwn(model,'supportedProbabilityBins')){
      const bins=model.supportedProbabilityBins;
      if(!Array.isArray(bins)||bins.some(b=>!Array.isArray(b)||b.length!==2||!b.every(finite)||b[0]<0||b[1]>1||b[0]>b[1]))
        return {...result,reason:'invalid_calibration'};
      if(!bins.some(b=>probability>=b[0]&&probability<=b[1]))
        return {...result,reason:'insufficient_calibration_support'};
    }
    return {...result,calibrated:true,probability,level:probability>=.8?'high':probability>=.5?'medium':'low',
      reason:'calibrated',profileId:model.profileId||null};
  }
  return {evaluate,referenceScore,scoreKind,featureNames:names.slice()};
});
