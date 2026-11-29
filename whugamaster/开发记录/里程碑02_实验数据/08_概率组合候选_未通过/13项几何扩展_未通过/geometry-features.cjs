'use strict';
// Five features derived only from existing original-input estimates. No engine state.
const finite=Number.isFinite,vec=p=>Array.isArray(p)&&p.length===3&&p.every(finite);
const names=['estimatedRange','observedPanelWidth','observedPanelHeight','plannedFutureSeconds','estimatedIncidenceCos'];
function features(point,center,width,height,horizon){
  if(!vec(point)||!vec(center)||![width,height,horizon].every(finite)||width<=0||height<=0||horizon<0)return null;
  const distance=Math.hypot(...point),normal=[point[0]-center[0],point[1]-center[1]],radius=Math.hypot(...normal);
  if(distance<=0||radius<1e-6)return null;
  const cosine=Math.min(1,Math.max(0,Math.abs(normal[0]*point[0]+normal[1]*point[1])/(radius*distance)));
  return [distance,width,height,horizon,cosine];
}
function online(basis){
  if(!basis?.valid||basis.coordinateFrame!=='rotation-stabilized-camera-origin'||basis.inputProfile!=='competition-observation-v1')return null;
  const armors=basis.estimatedFutureArmorsAuto,index=basis.selectedFutureArmor;
  if(!Array.isArray(armors)||armors.length!==4||!armors.every(vec)||!Number.isInteger(index)||index<0||index>=4)return null;
  if(!vec(basis.predictedImpactPosition)||Math.hypot(...armors[index].map((v,k)=>v-basis.predictedImpactPosition[k]))>1e-8)return null;
  const center=[0,1,2].map(k=>armors.reduce((s,p)=>s+p[k],0)/4);
  const values=features(armors[index],center,basis.panelWidth,basis.panelHeight,basis.futureSeconds);
  if(values&&(!finite(basis.distance)||Math.abs(values[0]-basis.distance)>1e-8))return null;
  return values;
}
function offline(record){
  const q=record?.quality,out=record?.output,armors=record?.observation?.armors,point=record?.evaluation?.estimatedImpactPosition;
  if(!q?.valid||q.inputProfile!=='competition-observation-v1'||out?.status!=='tracking'||
     out.coordinateFrame!=='rotation-stabilized-camera-origin'||!vec(out.center)||!vec(out.velocity)||
     !finite(out.flightTime)||out.flightTime<0||!finite(out.predictionDelaySeconds)||out.predictionDelaySeconds<0||
     !Array.isArray(armors)||!armors.length||armors.some(a=>![1,3,4,7].includes(a.number)||!finite(a.width)||!finite(a.height)||a.width<=0||a.height<=0))return null;
  // quality.valid requires this frame matched, hence lastMatchAge=0. Use the
  // frozen planned horizon, NOT the later HUD age, and do not add delay twice.
  const horizon=out.flightTime+out.predictionDelaySeconds;
  const center=out.center.map((v,k)=>v+out.velocity[k]*horizon);
  return features(point,center,Math.min(...armors.map(a=>a.width)),Math.min(...armors.map(a=>a.height)),horizon);
}
module.exports={names,online,offline};
