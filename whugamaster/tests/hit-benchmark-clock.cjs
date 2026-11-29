'use strict';
// Capture the actual interval-start optical axis before integration. This same
// helper is exercised by the constant-angular-speed contract regression.
async function advanceInterval({view,time,dt,control,submit}) {
  const atStart={yaw:view.yaw,pitch:view.pitch};
  const response=await submit(atStart,time);
  const next=control.step(atStart,dt,(time+dt)*1000);
  return {response,view:next};
}
function captureObservation(frame,captureTick,delayTicks){
  return {frame:JSON.parse(JSON.stringify(frame)),captureTick,availableTick:captureTick+delayTicks};
}
function deliverObservation(captured,currentTick,origin,hz=60){
  if(currentTick<captured.availableTick)throw Error('Observation is not available yet');
  const prediction={...captured.frame.prediction,delaySeconds:(currentTick-captured.captureTick)/hz};
  if(origin!==undefined)prediction.origin=origin.slice(); // Explicit historical comparison only.
  else if(captured.frame.observer||Object.hasOwn(prediction,'origin'))throw Error('Hidden position is forbidden by the original-input contract');
  return {...captured.frame,prediction};
}
module.exports={advanceInterval,captureObservation,deliverObservation};
