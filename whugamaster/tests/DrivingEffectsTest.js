'use strict';
const assert=require('assert').strict, fs=require('fs'), path=require('path'), vm=require('vm');
const listeners={}, nodes=new Map(), pulses=[];
const document={hidden:false,addEventListener:(name,fn)=>{listeners[name]=fn;},
  getElementById(id){if(!nodes.has(id))nodes.set(id,{addEventListener(){},setAttribute(){}});return nodes.get(id);}};
class Audio {
  constructor(){this.state='running';this.sampleRate=48000;this.currentTime=0;}
  createBuffer(){return {getChannelData:()=>new Float32Array(32)};}
  createGain(){return {connect(){},disconnect(){},gain:{setTargetAtTime(){},setValueAtTime(){},exponentialRampToValueAtTime(){}}};}
  createBiquadFilter(){return {frequency:{},Q:{},connect(){},disconnect(){}};}
  createBufferSource(){return {connect(){},disconnect(){},start(){pulses.push('scrape');},stop(){}};}
  createOscillator(){return {connect(){},disconnect(){},start(){pulses.push('thud');},stop(){},
    frequency:{setValueAtTime(){},exponentialRampToValueAtTime(){}}};}
}
const window={AudioContext:Audio};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'../web/driving-effects.js'),'utf8'),
  {window,document,AudioContext:Audio,localStorage:{getItem(){return null;}}});
const fx=window.whugaDriving;
const seat=(slot,x)=>({slot,role:slot?3:1,team:0,online:true,hp:100,respawn:0,x,y:0,z:30,groundY:0,
  stance:'standing',bodyHeight:.62,bodyScale:2/3,yaw:0,bodyYaw:0,pitch:0,lifeId:1,contactSeq:0,landSeq:0});
const state=(tick,a={},b={})=>({me:0,mode:'league',round:1,phase:'playing',tick,players:[{...seat(0,8),...a},{...seat(1,26),...b}]});
listeners.pointerdown();
let s=state(0);
fx.accept(s,1000);s=state(4,{x:9},{x:27});fx.accept(s,1060);
let frame=fx.sample(s,1105);
assert.equal(frame.players[0].x,9,'driver reads latest pose');
assert.equal(frame.players[1].x,26.5,'teammate midway between two host samples');
assert(frame.players[1].roll.every(a=>a>0),'forward displacement turns all four wheels');
s=state(8,{}, {x:27});fx.accept(s,1120);
const parked=fx.sample(s,1200).players[1].roll;
s=state(12,{}, {x:27});fx.accept(s,1180);
assert.deepEqual(fx.sample(s,1270).players[1].roll,parked,'blocked wheels do not spin');
s=state(16,{contactSeq:1,contactKind:'scrape'}, {x:26.3,contactSeq:1});fx.accept(s,1240);
frame=fx.sample(s,1241);
assert.equal(frame.players[1].x,26.3,'snap to confirmed contact');
assert(frame.players[1].roll.every((a,i)=>a<parked[i]),'pushed backward reverses wheel rotation');
assert.deepEqual(pulses,['scrape']);
s=state(20,{contactSeq:1,contactKind:'scrape',landSeq:1},{lifeId:2,x:81});fx.accept(s,1300);
assert.equal(fx.sample(s,1301).players[1].x,81,'never interpolate across a respawn');
assert.deepEqual(Array.from(fx.sample(s,1301).players[1].roll),[0,0,0,0]);
assert.deepEqual(pulses,['scrape','thud'],'one pulse per local event');
fx.accept({...s,tick:21},1310);
assert.deepEqual(pulses,['scrape','thud'],'held contact is silent');
document.hidden=true;
s=state(25,{contactSeq:2,landSeq:2});fx.accept(s,1370);
assert.deepEqual(pulses,['scrape','thud'],'hidden tabs stay silent');
s={...state(0),round:2};fx.accept(s,1430);
assert.equal(fx.sample(s,1431).players[1].x,26);
assert.deepEqual(Array.from(fx.sample(s,1431).players[1].roll),[0,0,0,0]);
s=state(0,{}, {x:9});fx.clear();fx.accept(s,1500);s=state(4,{x:9},{x:10});fx.accept(s,1560);
assert.equal(fx.sample(s,1575).players[1].x,10,'local vehicle and close neighbours share one authoritative pose time');
console.log('PASS driving effects: local/remote timing, forward/backward/blocked wheels, contact/respawn/round resets, one sound per event, background mute');
