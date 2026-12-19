'use strict';
// Deterministic camera-only checks. No room, browser, network or device is opened.
const assert=require('node:assert/strict');
const Control=require('../web/aim-control.js');
const rad=n=>n*Math.PI/180,deg=n=>n*180/Math.PI;
const wrap=n=>Math.atan2(Math.sin(n),Math.cos(n));
const result=(yaw=0,pitch=0,extra={})=>({status:'tracking',valid:true,planControl:true,controlEligible:true,
  matchedThisFrame:true,lastMatchAge:0,yaw,pitch,...extra});
let checks=0;
function ok(condition,message){assert.ok(condition,message);checks++;}
function near(a,b,tol,message){ok(Math.abs(a-b)<=tol,`${message}: ${a} vs ${b}`);}
function fixture(options={}) {
  const c=new Control(options);let now=1000,view={yaw:0,pitch:0};
  return {c,get now(){return now;},get view(){return {...view};},set view(v){view={...v};},
    accept(out,ageMs=0){return c.accept(out,now,{ageMs});},
    step(dt=1/60){now+=dt*1000;const out=c.step(view,dt,now);view={yaw:out.yaw,pitch:out.pitch};return out;},
    advance(ms){now+=ms;}};
}
{
  const f=fixture();f.accept(result(.4,.1,{status:'detecting'}));
  const out=f.step();ok(!out.active && out.reason==='confirming','valid detecting cannot take the camera');near(out.yaw,0,0,'no unconfirmed yaw');
  f.accept(result(.4,.1,{status:'temp_lost',matchedThisFrame:false,lastMatchAge:.05}));
  ok(!f.step().active,'short loss cannot acquire an unseen target');
  f.accept(result(.4,.1,{controlEligible:false}));ok(!f.step().active,'worker eligibility is respected');
}
{
  const f=fixture({pitchOffset:rad(5)});f.accept(result(.4,.1));const first=f.step();
  ok(first.active && first.yaw>0 && first.yaw<rad(1),'initial capture eases in');
  for(let i=0;i<120;i++){if(i%3===0)f.accept(result(.4,.1));f.step();}
  near(f.view.yaw,.4,.00001,'predicted lead angle is retained without recomputing ballistics');
  near(f.view.pitch,.1+rad(5),.00001,'explicit optical-to-view pitch offset');
}
{
  const f=fixture();f.view={yaw:rad(179),pitch:0};f.accept(result(rad(-179)));
  const before=f.view.yaw,out=f.step();ok(wrap(out.yaw-before)>0,'yaw wrap follows the short two-degree route');
  for(let i=0;i<80;i++){if(i%3===0)f.accept(result(rad(-179)));f.step();}
  near(wrap(f.view.yaw-rad(-179)),0,.00001,'wrapped target settles');
}
{
  const f=fixture();f.accept(result(.5));for(let i=0;i<6;i++)f.step();
  f.accept(result(-2,1,{status:'temp_lost',matchedThisFrame:false,lastMatchAge:.07}));
  const coast=f.step();ok(coast.active && coast.mode==='coasting' && coast.weight<1,'loss coasts with reduced strength');
  ok(coast.yaw>0,'unmatched extrapolation cannot replace the last reliable direction');
  f.advance(100);const lost=f.step();ok(!lost.active,'loss expires by elapsed seconds');
  const manual={yaw:-.4,pitch:.2};const untouched=f.c.step(manual,1/60,f.now+17);
  near(untouched.yaw,manual.yaw,1e-12,'inactive controller leaves manual yaw');
  f.view=manual;f.accept(result(-.1,.2));const reacquire=f.step();
  ok(reacquire.active && reacquire.yaw>-.4 && reacquire.yaw<-.39,'reacquisition starts smoothly from manual view');
}
{
  const f=fixture();f.accept(result(.1));f.step();f.advance(45);
  f.accept(result(2));const rejected=f.step();ok(rejected.mode==='rechecking','single abrupt target jump is checked');
  ok(rejected.yaw<.1,'outlier is not applied');
  f.accept(result(.1));ok(f.step().mode==='tracking','consistent old target cancels the outlier');
  f.advance(40);f.accept(result(.23));ok(f.step().mode==='tracking','ordinary moving or switched plate angle is accepted');
  f.advance(40);f.accept(result(.9));ok(f.step().mode==='rechecking','larger switch waits for confirmation');
  f.advance(45);f.accept(result(.91));const confirmed=f.step();ok(confirmed.mode==='tracking','repeated consistent new direction can be accepted');
  ok(confirmed.yaw<.5,'confirmed large direction remains rate limited');
}
{
  const f=fixture();f.accept(result(.4,0,{time:1e12}),20);f.step();f.advance(385);
  ok(!f.step().active,'missing replies expire using only browser time');
  f.accept(result(.4,0,{time:-1e12,lastMatchAge:0}),401);ok(!f.c.active,'aged transport is not refreshed on receipt');
  f.accept(result(.4));f.step();f.accept(result(0,0,{valid:false,status:'lost'}));ok(!f.c.active,'explicit loss immediately returns control');
  f.accept(result(0,0,{lastMatchAge:NaN}));ok(!f.c.active,'malformed age is refused');
  f.accept(result(2));ok(!f.step().active,'initial capture cannot pull toward an out-of-view target');
}
{
  const f=fixture({maxSpeed:1,maxAcceleration:4,gain:16});let previous=0,lastAverage=0;
  const dt=1/120;
  for(let i=0;i<150;i++) {
    if(i%6===0)f.accept(result(i<90?.8:-.3));
    const out=f.step(dt),average=wrap(out.yaw-previous)/dt;
    ok(Math.abs(average)<=1+1e-9,'camera speed is bounded');
    ok(Math.abs(average-lastAverage)<=4*dt+1e-7,'camera acceleration is bounded, including direction reversal');
    previous=out.yaw;lastAverage=average;
  }
}
{
  const f=fixture();f.accept(result(.4,.1));f.step();f.c.reset();
  ok(!f.c.active && !f.step().active,'reset releases camera and old target');
  assert.throws(()=>new Control({maxSpeed:0}));checks++;
  assert.throws(()=>new Control({fullStrengthAge:.2,maxHoldAge:.18}));checks++;
  assert.throws(()=>f.c.step({yaw:NaN,pitch:0},.02,f.now));checks++;
}
{
  // A moving reference should not acquire a permanent low-pass lag. Compare
  // the same continuous game angle with/without Planner rate feedforward.
  function moving(useRate) {
    const c=new Control();let view={yaw:0,pitch:0},sum=0,count=0;
    for(let i=0;i<360;i++) {
      const t=i/120;
      if(i%8===0)c.accept(result(.4*t,0,{yawRate:useRate?.4:0,pitchRate:0}),t*1000);
      view=c.step(view,1/120,(t+1/120)*1000);
      if(t>1){sum+=Math.abs(wrap(view.yaw-.4*(t+1/120)));count++;}
    }
    return sum/count;
  }
  const assisted=moving(true),held=moving(false);
  ok(assisted<held*.3,'Planner angular rate removes most of the camera smoothing lag');
  ok(assisted<rad(.3),'constant angular motion remains within 0.3 degrees');
}
{
  const f=fixture();
  f.accept(result(.2,0,{predictionDelaySeconds:.28}),320);
  ok(f.step().active,'host-compensated projection delay is not counted twice');
  f.accept(result(.2,0,{predictionDelaySeconds:.1}),520);
  ok(!f.c.active,'uncompensated old result still releases the camera');
}
{
  // An independent analytic reference: both angles are affine functions of
  // elapsed time. The camera returned by step belongs to the END of that
  // interval. No controller internals or integration formula are copied here.
  const cadences=[
    ['12fps',[1/12]],['30fps',[1/30]],['60fps',[1/60]],['120fps',[1/120]],
    ['jitter',[1/120,1/30,1/60,.045,.012,.021]]
  ];
  const timing=[];
  for(const [name,intervals] of cadences){
    const c=new Control({pitchOffset:0});
    const epoch=123456,yawRate=.45,pitchRate=-.1,startYaw=3;
    let t=0,i=0,view={yaw:startYaw,pitch:0};
    const yawErrors=[],pitchErrors=[];
    while(t<10){
      const dt=Math.min(intervals[i++%intervals.length],10-t);
      // A fresh reference at each interval start isolates integration timing
      // from the independently tested policy that weakens old observations.
      c.accept(result(wrap(startYaw+yawRate*t),pitchRate*t,{yawRate,pitchRate}),epoch+t*1000,{ageMs:0});
      view=c.step(view,dt,epoch+(t+dt)*1000);
      if(t>4){yawErrors.push(wrap(view.yaw-(startYaw+yawRate*(t+dt))));pitchErrors.push(view.pitch-pitchRate*(t+dt));}
      t+=dt;
    }
    const maxAbs=values=>Math.max(...values.map(Math.abs));
    const mean=values=>values.reduce((a,b)=>a+b,0)/values.length;
    ok(maxAbs(yawErrors)<rad(.06),name+' constant yaw rate matches the interval-end reference, including wrap');
    ok(maxAbs(pitchErrors)<rad(.06),name+' constant pitch rate matches the interval-end reference');
    timing.push({cadence:name,meanYawErrorRad:mean(yawErrors),maxYawErrorRad:maxAbs(yawErrors),meanPitchErrorRad:mean(pitchErrors)});
  }
  console.log(JSON.stringify({test:'camera-timing-analytic-reference',timing}));
}
console.log(JSON.stringify({test:'game-aim-control',checks,passed:true}));
