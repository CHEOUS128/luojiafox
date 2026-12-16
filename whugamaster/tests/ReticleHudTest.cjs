'use strict';
// Presentation/lifecycle checks only. No room, renderer, worker or projectile.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const Hud=require('../web/reticle-hud.js');
const Client=require('../web/autoaim-client.js'),Controller=require('../web/aim-control.js');
let checks=0;
function check(value,label){checks++;assert.ok(value,label);}
function near(actual,expected,label){checks++;assert.ok(Math.abs(actual-expected)<1e-12,label+': '+actual+' vs '+expected);}
function timers(start=0){
  let now=start,next=0;const jobs=new Map();
  return {clock:()=>now,setTimeout(fn,delay){const id=++next;jobs.set(id,{at:now+delay,fn});return id;},clearTimeout(id){jobs.delete(id);},
    at(value){now=value;let due;while((due=[...jobs].find(([,j])=>j.at<=now))){jobs.delete(due[0]);due[1].fn();}},
    advance(delta){this.at(now+delta);return now;}};
}
function dom(){
  const classes=new Set(),nodes=Object.fromEntries(['heat','heat-text','wait','quality-caption','probability','probability-bar'].map(name=>[
    '[data-reticle-'+name+']',{style:{setProperty(k,v){this[k]=v;}},classList:{toggle(k,on){if(on)classes.add(k);else classes.delete(k);}},textContent:'',hidden:false}]));
  return {root:{querySelector:s=>nodes[s],dataset:{}},nodes,classes};
}
const player={heat:60,heatLimit:120,fireWaitReason:'ready',heatLocked:false};
const quality={valid:true,scoreKind:'aim-reference-v1',referenceScore:.78,calibrated:false,probability:null,profileId:''};
const input={player,quality,assist:true,tracking:true,qualityAgeMs:50};
let view=Hud.presentation(input);
check(view.referenceText==='78%'&&view.caption==='命中参考','reference score needs no probability calibration approval');
check(view.heatRatio===.5&&view.heatColor==='rgb(232,239,240)','low heat remains white and proportional');
view=Hud.presentation({...input,quality:{...quality,reason:'calibration_rejected'},player:{...player,heat:114,fireWaitReason:'heat'}});
check(view.referenceText==='78%'&&view.heatWait&&view.waitText==='冷却等待','reference, rejected historical probability and heat wait remain separate');
check(Hud.heatColor(1)==='rgb(255,85,78)'&&Hud.heatColor(.8)!==Hud.heatColor(.5),'high heat retains orange/red feedback');
for(const value of [0,1,.004950495,.995049505,.01,.99]){
 check(Hud.presentation({...input,quality:{...quality,referenceScore:value}}).referenceText===Math.round(value*100)+'%','reference endpoints use integer 0 through 100');
}
for(const extra of [{assist:false},{tracking:false},{qualityAgeMs:201},{qualityAgeMs:Infinity},{qualityAgeMs:-1},{offline:true},
 {quality:{...quality,valid:false}},{quality:{...quality,scoreKind:'other-score'}},{quality:{...quality,referenceScore:NaN}},
 {quality:{...quality,referenceScore:1.1}},{quality:{...quality,referenceScore:-.1}},{quality:{...quality,referenceScore:null}},
 {quality:{valid:true,calibrated:true,probability:1,profileId:'old-model'}}]){
 const missing=Hud.presentation({...input,...extra});
 check(missing.referenceScore===null&&missing.referenceText==='--','invalid/lost/old/offline data never falls back to a historical probability');
}
check(Hud.presentation({...input,qualityAgeMs:200}).referenceText==='78%','age exactly 200ms remains available');
check(Hud.presentation({...input,quality:{...quality,reason:'stale'}}).caption==='数据过期','quality stale result is explicit');
check(Hud.presentation({...input,quality:{...quality,valid:false,reason:'calibration_rejected'}}).caption==='等待参考','old rejected model wording is removed');
check(!Hud.presentation({...input,player:{}}).heatValid,'missing heat does not look cold');
const time=timers(),page=dom(),widget=Hud.create(page.root,time);
let rendered=widget.update({...input,qualityAgeMs:0});
check(page.nodes['[data-reticle-probability]'].textContent==='78%','first valid score appears directly');
near(rendered.displayedReferenceScore,.78,'first score is not smoothed from zero');
check(page.nodes['[data-reticle-probability-bar]'].style.transition==='none','no second CSS smoothing can retain a stale bar');
time.at(200);rendered=widget.update({...input,quality:{...quality,referenceScore:1}});
const risen=.78+.22*(1-Math.exp(-1));near(rendered.displayedReferenceScore,risen,'rise uses a 200ms exponential time constant');
time.at(280);rendered=widget.update({...input,quality:{...quality,referenceScore:0}});
near(rendered.displayedReferenceScore,risen*Math.exp(-1),'fall uses an 80ms exponential time constant');
check(Number.parseFloat(page.nodes['[data-reticle-probability-bar]'].style.width)===rendered.displayedReferenceScore*100,'bar and number use the same smoothed score');
widget.resetReference();
check(page.nodes['[data-reticle-probability]'].textContent==='--'&&page.nodes['[data-reticle-probability-bar]'].style.width==='0%','explicit reset immediately clears number and bar');
check(page.nodes['[data-reticle-heat-text]'].textContent==='60 / 120','reference reset leaves heat feedback intact');
rendered=widget.update({...input,quality:{...quality,referenceScore:.3},referenceSession:'a'});
near(rendered.displayedReferenceScore,.3,'reacquisition starts directly at the new score');
time.advance(10);rendered=widget.update({...input,quality:{...quality,referenceScore:1},referenceSession:'b'});
near(rendered.displayedReferenceScore,1,'new session does not smooth from the previous session');
for(const extra of [{assist:false},{tracking:false},{qualityAgeMs:201},{offline:true},{quality:{...quality,valid:false}},{quality:{...quality,referenceScore:null}}]){
 widget.update({...input,quality:{...quality,referenceScore:1}});widget.update({...input,...extra});
 check(page.nodes['[data-reticle-probability]'].textContent==='--'&&page.nodes['[data-reticle-probability-bar]'].style.width==='0%','every invalid transition cancels a prior high score synchronously');
}
widget.update({...input,qualityAgeMs:0,quality:{...quality,referenceScore:1}});time.advance(200);
check(page.nodes['[data-reticle-probability]'].textContent==='100%','timer allows the exact freshness boundary');
time.advance(1);
check(page.nodes['[data-reticle-probability]'].textContent==='--'&&page.root.dataset.qualityState==='stale','freshness expiry clears without another HUD redraw');
widget.update({...input,qualityAgeMs:0});time.advance(100);widget.resetReference();time.advance(20);widget.update({...input,qualityAgeMs:0,quality:{...quality,referenceScore:.5}});time.advance(81);
check(page.nodes['[data-reticle-probability]'].textContent==='50%','cancelled expiry from an old lifetime cannot clear a new score');
widget.resetReference();
widget.update({...input,qualityAgeMs:0,quality:{...quality,referenceScore:1,features:[0,0,0,.15]}});time.advance(50);
check(page.nodes['[data-reticle-probability]'].textContent==='100%','Host-compensated 150ms observation has only 50ms freshness left');
time.advance(1);
check(page.nodes['[data-reticle-probability]'].textContent==='--'&&page.nodes['[data-reticle-probability-bar]'].style.width==='0%','compensated observation expires at 201ms without another update');
check(Hud.presentation({...input,qualityAgeMs:100,quality:{...quality,features:[0,0,0,.15]}}).referenceAgeMs===150,'observation and remainder ages take maximum instead of summing');
widget.resetReference();

// Execute the real game.js callback/transport lifecycle with the real HUD.
// Projection math is supplied a valid score fixture; AimQualityTest tests that math.
const flush=async()=>{for(let n=0;n<16;n++)await Promise.resolve();};
function gameHarness(){
 const now=timers(1000),display=dom(),hud=Hud.create(display.root,now),elements=new Map(),requests=[],closes=[];
 let serial=0;
 class Element {constructor(){this.style={setProperty(){}};this.classList={toggle(){},add(){},remove(){}};this.dataset={};this.clientWidth=1280;this.clientHeight=720;this.options=[];}
  addEventListener(){} focus(){} querySelectorAll(){return [];} querySelector(){return new Element();}}
 const element=id=>{if(!elements.has(id))elements.set(id,new Element());return elements.get(id);};
 const document={getElementById:element,querySelectorAll:()=>[],querySelector:()=>new Element(),addEventListener(){},hidden:false};
 const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
 const armor={points:[[300,160],[340,160],[340,190],[300,190]],color:'blue',number:3,type:'small',width:.19,height:.1364};
 const fetch=(url,init)=>{const body=JSON.parse(init.body);if(url==='/api/aim/close'){closes.push(body.session);return Promise.resolve({ok:true,json:async()=>({closed:true})});}
  assert.equal(url,'/api/aim/game');return new Promise(resolve=>requests.push({body,resolve}));};
 class TestClient extends Client {constructor(options){super({...options,fetch,clock:now.clock,makeSession:()=>(++serial).toString(16).padStart(32,'0'),setTimeout:()=>1,clearTimeout(){}});}}
 const window={WhugaAimControl:Controller,WhugaAutoAimClient:TestClient,WhugaReticleHud:{create:()=>hud},WhugaAimQuality:{evaluate:b=>b},
  whugaKeys:{cancelCapture(){},code:x=>x,label:x=>x},fieldPings:{bind(){},snapshot(){},reset(){},controls(){}},
  whugaDriving:{accept(){},clear(){}},matchHud:{reset(){},update(){}},whugaSeats:{bind(){},reset(){},update(){},peek:{cancel(){}}},addEventListener(){},
  whugaArena:{observeMain:()=>({schema:'whuga-observation-v1',camera,yaw:0,pitch:0,armors:[armor]})}};
 const filename=path.resolve(__dirname,'../web/game.js'),source=fs.readFileSync(filename,'utf8'),bootstrap=source.lastIndexOf('  (async()=>{');
 assert.ok(bootstrap>source.indexOf('function frame(now)'));
 const exposed=`window.__test={initialize(s){token='test-seat';applyState(s);},applyState,setAssist,followGamePanel,updateHud,
 deliver(output,meta){assistClient.onResult(output,meta);},snapshot(){return {enabled:assistEnabled,active:aimControl.active,tracking:qualityTracking};}};\n})();`;
 vm.runInNewContext(source.slice(0,bootstrap)+exposed,{window,document,Image:class{},Option:class{},performance:{now:now.clock},
  setInterval(){},clearInterval(){},setTimeout(){},clearTimeout(){},requestAnimationFrame(){},
  sessionStorage:{setItem(){},removeItem(){},getItem(){return null;}},AbortController,console},{filename});
 const api=window.__test;
 const state=(stance='standing',tick=1)=>({me:0,round:1,phase:'playing',mode:'duel',tick,simulation:{tickHz:60},
  players:[{slot:0,team:0,role:3,lifeId:1,hp:100,respawn:0,stance,yaw:0,pitch:0,heatLocked:false,...player},
   {slot:1,team:1,role:3,lifeId:1,hp:100,respawn:0,stance:'standing',yaw:0,pitch:0,heatLocked:false}]});
 const result=(input,extra={})=>({seq:input.seq,time:input.time,status:'tracking',valid:true,yaw:.05,pitch:.02,matchedThisFrame:true,controlEligible:true,quality:{...quality,referenceScore:.9},...extra});
 const finish=(i,extra={})=>requests[i].resolve({ok:true,json:async()=>result(requests[i].body.observation,extra)});
 const text=()=>display.nodes['[data-reticle-probability]'].textContent;
 const bar=()=>display.nodes['[data-reticle-probability-bar]'].style.width;
 return {api,state,finish,requests,now,text,bar,result,hud};
}
(async()=>{
 const h=gameHarness(),standing=h.state();h.api.initialize(standing);h.api.setAssist(true);
 h.api.followGamePanel(standing,h.now.advance(70));h.finish(0);await flush();h.api.updateHud(h.now.clock());
 check(h.text()==='90%','actual game transport and HUD show the first reference score');
 h.api.setAssist(false);
 check(h.text()==='--'&&h.bar()==='0%','R off clears before another HUD redraw');
 h.api.setAssist(true);h.api.followGamePanel(h.state('standing',2),h.now.advance(70));h.finish(1);await flush();h.api.updateHud(h.now.clock());
 check(h.text()==='90%','R on can reacquire a direct value');
 h.api.followGamePanel(h.state('standing',3),h.now.advance(70));h.api.applyState(h.state('low',4));
 check(h.api.snapshot().enabled&&h.text()==='--'&&h.bar()==='0%','C transition preserves R but immediately clears the actual HUD');
 h.finish(2);await flush();
 check(h.text()==='--'&&h.bar()==='0%','late old-posture result cannot restore a cleared score');
 h.api.followGamePanel(h.state('low',5),h.now.advance(70));h.finish(3);await flush();h.api.updateHud(h.now.clock());
 check(h.text()==='90%','new posture session can display a fresh score');
 h.api.deliver(h.result({seq:999,time:2},{quality:{...quality,referenceScore:.1}}),{session:'other-confirmed-session',ageMs:0});
 check(h.text()==='--'&&h.bar()==='0%','different result session clears immediately before redraw');h.api.updateHud(h.now.clock());
 check(h.text()==='10%','different session starts directly without old smoothing');
 h.api.deliver(h.result({seq:1000,time:3},{status:'detecting'}),{session:'other-confirmed-session',ageMs:0});
 check(h.text()==='--'&&h.bar()==='0%','confirmation result immediately clears actual HUD');
 h.api.followGamePanel(h.state('low',6),h.now.advance(70));h.finish(4);await flush();h.api.updateHud(h.now.clock());
 check(h.text()==='90%','fresh tracking recovers after confirmation');
 h.api.followGamePanel(h.state('low',7),h.now.advance(70));h.finish(5,{status:'temp_lost'});await flush();
 check(h.text()==='--'&&h.bar()==='0%','short-loss status immediately clears actual HUD even if camera coasts');
 h.hud.resetReference();
 const html=fs.readFileSync(path.join(__dirname,'../web/index.html'),'utf8'),css=fs.readFileSync(path.join(__dirname,'../web/style.css'),'utf8');
 check(html.includes('reticle-telemetry')&&html.includes('/reticle-hud.js'),'production page retains the HUD');
 check(css.includes('pointer-events:none')&&css.includes('.heat-side.left')&&css.includes('.heat-side.right'),'existing transparent heat layout stays available');
 console.log('PASS '+checks+' reticle reference HUD checks: endpoints, calibration independence, asymmetric smoothing, immediate resets, expiry and real game lifecycle.');
})().catch(error=>{console.error(error.stack);process.exitCode=1;});
