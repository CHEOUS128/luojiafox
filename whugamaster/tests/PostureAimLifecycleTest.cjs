'use strict';
// Runs the real game.js closure with a DOM facade and the real async transport.
// No browser, live room or worker is started. Only startup IO/painting is omitted.
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm'),path=require('node:path');
const Client=require('../web/autoaim-client.js'),Controller=require('../web/aim-control.js');
const filename=path.resolve(__dirname,'../web/game.js'),source=fs.readFileSync(filename,'utf8');
let checks=0;
function check(value,label){checks++;assert.ok(value,label);}
const flush=async()=>{for(let n=0;n<16;n++)await Promise.resolve();};
function harness(){
  let now=1000,serial=0,resets=0;
  const requests=[],closes=[],elements=new Map();
  class Element {
    constructor(){this.style={setProperty(){}};this.classList={toggle(){},add(){},remove(){}};this.dataset={};this.clientWidth=1280;this.clientHeight=720;this.options=[];}
    addEventListener(){} focus(){} querySelectorAll(){return [];} querySelector(){return new Element();}
  }
  const element=id=>{if(!elements.has(id))elements.set(id,new Element());return elements.get(id);};
  const document={getElementById:element,querySelectorAll:()=>[],querySelector:()=>new Element(),addEventListener(){},hidden:false};
  const camera={width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5};
  const armor={points:[[300,160],[340,160],[340,190],[300,190]],color:'blue',number:3,type:'small',width:.19,height:.1364};
  const fetch=(url,init)=>{
    const body=JSON.parse(init.body);
    if(url==='/api/aim/close'){closes.push(body.session);return Promise.resolve({ok:true,json:async()=>({closed:true})});}
    assert.equal(url,'/api/aim/game');
    return new Promise(resolve=>requests.push({body,resolve}));
  };
  class TestClient extends Client {constructor(options){super({...options,fetch,clock:()=>now,makeSession:()=>(++serial).toString(16).padStart(32,'0'),setTimeout:()=>1,clearTimeout(){}});}}
  class TestControl extends Controller {reset(...args){resets++;return super.reset(...args);}}
  const window={WhugaAimControl:TestControl,WhugaAutoAimClient:TestClient,WhugaReticleHud:{create:()=>({update(){},resetReference(){}})},
    whugaKeys:{cancelCapture(){},code:x=>x,label:x=>x},fieldPings:{bind(){},snapshot(){},reset(){}},
    whugaDriving:{accept(){},clear(){}},matchHud:{reset(){}},whugaSeats:{bind(){},reset(){},peek:{cancel(){}}},addEventListener(){},
    whugaArena:{observeMain:()=>({schema:'whuga-observation-v1',camera,yaw:0,pitch:0,armors:[armor],
      diagnostics:{cameraPosition:[99,99,99],velocity:[99,99,99]}})}};
  const bootstrap=source.lastIndexOf('  (async()=>{');
  assert.ok(bootstrap>source.indexOf('function frame(now)'),'only startup bootstrap is replaced in memory');
  const exposed=`window.__test={initialize(s){token='test-seat';applyState(s);},applyState,setAssist,followGamePanel,
    snapshot(){return {enabled:assistEnabled,quality:aimQuality,tracking:qualityTracking,active:aimControl.active,key:assistViewKey()};}};\n})();`;
  vm.runInNewContext(source.slice(0,bootstrap)+exposed,{window,document,Image:class{},Option:class{},performance:{now:()=>now},
    setInterval(){},clearInterval(){},setTimeout(){},clearTimeout(){},requestAnimationFrame(){},
    sessionStorage:{setItem(){},removeItem(){},getItem(){return null;}},AbortController,console},{filename});
  const api=window.__test;
  function state(stance='standing',tick=1){return {me:0,round:1,phase:'playing',mode:'duel',tick,simulation:{tickHz:60},
    players:[{slot:0,team:0,lifeId:1,hp:100,respawn:0,stance,yaw:0,pitch:0,heatLocked:false,eyeHeight:99},
      {slot:1,team:1,lifeId:1,hp:100,respawn:0,stance:'standing',yaw:0,pitch:0,heatLocked:false}]};}
  function finish(index){const request=requests[index],o=request.body.observation;
    request.resolve({ok:true,json:async()=>({seq:o.seq,time:o.time,status:'tracking',valid:true,yaw:.05,pitch:.02,
      matchedThisFrame:true,controlEligible:true,quality:{valid:true,calibrated:true,probability:.9,profileId:'unit-lifecycle'}})});}
  return {api,state,finish,requests,closes,get resets(){return resets;},advance(){now+=70;return now;}};
}
(async()=>{
  const h=harness(),standing=h.state();h.api.initialize(standing);h.api.setAssist(true);
  h.api.followGamePanel(standing,h.advance());h.finish(0);await flush();
  check(h.api.snapshot().enabled&&h.api.snapshot().active,'actual game starts a valid R follow');
  check(h.api.snapshot().quality?.probability===.9,'accepted result populates quality before posture change');
  const before=h.resets;h.api.applyState(h.state('standing',2));
  check(h.resets===before,'unchanged posture does not reset actual controller');
  check(h.api.snapshot().quality?.probability===.9,'unchanged posture keeps fresh quality');
  h.api.followGamePanel(h.state('standing',3),h.advance());
  const oldSession=h.requests[1].body.observation.session,oldKey=h.api.snapshot().key;
  const low=h.state('low',4);h.api.applyState(low);
  check(h.api.snapshot().enabled,'C transition preserves R enabled intent');
  check(!h.api.snapshot().active&&h.api.snapshot().quality===null&&!h.api.snapshot().tracking,'C transition clears controller and quality immediately');
  check(h.api.snapshot().key!==oldKey,'known low mode changes view identity');
  check(h.closes.includes(oldSession),'old-posture session is closed');
  h.finish(1);await flush();
  check(h.api.snapshot().quality===null&&!h.api.snapshot().active,'late old-posture result cannot repopulate quality or camera follow');
  h.api.followGamePanel(low,h.advance());
  const newPacket=h.requests[2].body.observation;
  check(newPacket.reset===true&&newPacket.session!==oldSession,'new posture starts a fresh confirmed-frame session');
  check(!('observer' in newPacket)&&!('position' in newPacket)&&!('velocity' in newPacket)&&!('stance' in newPacket)&&!('eyeHeight' in newPacket),'posture is lifecycle metadata, not an inference observation');
  h.finish(2);await flush();
  check(h.api.snapshot().enabled&&h.api.snapshot().quality?.probability===.9,'new-posture result can reacquire without pressing R again');
  for(let n=0;n<6;n++){
    const pendingState=h.state(n%2?'standing':'low',10+n*3);h.api.applyState(pendingState);
    h.api.followGamePanel(pendingState,h.advance());const requestIndex=h.requests.length-1;
    const next=h.state(n%2?'low':'standing',11+n*3);h.api.applyState(next);h.finish(requestIndex);await flush();
    check(h.api.snapshot().enabled,'rapid posture changes keep R intention');
    check(h.api.snapshot().quality===null&&!h.api.snapshot().active,'each rapidly superseded result is discarded');
  }
  const snapshot=h.api.snapshot(),same=h.resets;
  h.api.applyState(h.state('low',50)); // previous loop finishes low
  check(h.resets===same&&h.api.snapshot().key===snapshot.key,'repeated final posture does not cause a reset loop');
  const q=harness();q.api.initialize(q.state('standing'));q.api.setAssist(true);const jumps=q.resets;
  q.api.applyState(q.state('air',2));q.api.applyState(q.state('standing',3));
  check(q.resets===jumps,'ordinary jump/landing does not pretend the low-mode reference changed');
  q.api.setAssist(false);q.api.applyState(q.state('low',4));
  check(!q.api.snapshot().enabled,'C never turns a disabled R assist on');
  console.log('PASS '+checks+' actual game posture lifecycle checks: late-result isolation, R preservation, quality clearing, rapid changes, unchanged pose and strict observation payload.');
})().catch(error=>{console.error(error.stack);process.exitCode=1;});
