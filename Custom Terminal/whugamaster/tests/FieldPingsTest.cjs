'use strict';
// Exercise delivery-vs-human acknowledgement using a rendered-canvas boundary.
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict'),path=require('node:path');
let now=0,raf=[],sent=[],hit=null;
class Element {
  constructor(id=''){this.id=id;this.width=400;this.height=240;this.children=[];this.listeners={};this.textContent='';this.classList={add(){},remove(){}};}
  setAttribute(){} addEventListener(n,fn){this.listeners[n]=fn;}
  getBoundingClientRect(){return {left:10,top:10,width:400,height:240};}
  replaceChildren(){this.children=[];} append(child){this.children.push(child);}
  click(){if(!this.disabled)this.onclick?.();}
}
const ids=Object.fromEntries(['ping-place','ping-responses','ping-status','large-map','ping-toast','mini','mini-ping'].map(id=>[id,new Element(id)]));
const document={hidden:false,getElementById:id=>ids[id],createElement:()=>new Element(),elementFromPoint:()=>hit};
const sandbox={window:{},document,performance:{now:()=>now},innerWidth:1000,innerHeight:800,requestAnimationFrame:fn=>(raf.push(fn),raf.length),cancelAnimationFrame(){raf=[];}};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'../web/field-pings.js'),'utf8'),sandbox);
const pings=sandbox.window.fieldPings;
pings.bind(async command=>{sent.push(command);},()=>{});
const players=[{slot:0,team:0,role:1,online:true},{slot:1,team:1,role:1,online:true},{slot:2,team:0,role:3,online:true},{slot:3,team:0,role:4,online:true}];
const mark=(slot=0,id=1)=>({slot,id,x:50,z:30,ageMs:0,received:[],displayed:[]});
const state=(me=2,marks=[mark()],round=1)=>({me,players,round,phase:'playing',world:{width:100,depth:60},teamPings:{seq:0,marks}});
const canvas=ids['large-map'];
const ctx=new Proxy({canvas,measureText:s=>({width:s.length*7})},{get:(t,k)=>k in t?t[k]:()=>{}});
async function frame(s){pings.draw(ctx,s,players[s.me],true);const callbacks=raf;raf=[];callbacks.forEach(f=>f());await Promise.resolve();await Promise.resolve();}
(async()=>{
  let s=state();pings.snapshot(s);pings.controls('map',false);
  assert.equal(sent.length,0,'network snapshot must not report delivery or human response');
  document.hidden=true;hit=canvas;await frame(s);
  assert.equal(sent.length,0,'hidden browser must not report display');
  document.hidden=false;hit=new Element('overlay');await frame(s);
  assert.equal(sent.length,0,'covered canvas must not report display');
  hit=canvas;await frame(s);
  assert.equal(sent.length,1);assert.equal(sent[0].action,'display');
  assert.ok(!sent.some(c=>c.action==='ack'),'visible marker is not a human confirmation');
  await frame(s);assert.equal(sent.length,1,'one display receipt per id');
  pings.controls('map',false);ids['ping-responses'].children[0].click();await Promise.resolve();await Promise.resolve();
  assert.equal(sent[1].action,'ack','only active click creates received acknowledgement');
  s=state(0,[{...mark(),displayed:[2],received:[3]}]);pings.snapshot(s);pings.controls('map',false);
  const summary=ids['ping-responses'].children.find(e=>e.className==='ping-receipts');
  assert.match(summary.textContent,/红3 已显示/);assert.match(summary.textContent,/红4 已收到/);
  ids['ping-responses'].children[0].click();await Promise.resolve();await Promise.resolve();
  assert.equal(sent.at(-1).action,'withdraw');
  s=state(2,[mark(0,2)]);pings.snapshot(s);pings.controls('map',false);
  ids['ping-place'].click();assert.equal(pings.isArmed(),true);
  await frame(s);assert.equal(sent.at(-1).action,'display');assert.equal(sent.at(-1).id,2);
  assert.equal(pings.isArmed(),true,'background display receipt must not cancel placement');
  pings.cancel();pings.controls('map',true);s=state(2,[mark(0,3)]);pings.snapshot(s);await frame(s);
  assert.ok(!sent.some(c=>c.action==='display'&&c.id===3),'offline client must not claim display');
  pings.controls('map',false);await frame(s);assert.equal(sent.at(-1).id,3);
  // Full-map zoom hooks must affect screen visibility and inverse placement.
  sandbox.window.whugaSeats={mapOutput:()=>({u:2,v:2}),mapInput:()=>({clientX:110,clientY:70})};
  s=state(2,[mark(0,4)]);pings.snapshot(s);await frame(s);
  assert.ok(!sent.some(c=>c.action==='display'&&c.id===4),'zoomed-offscreen marker is not displayed');
  ids['ping-place'].click();ids['large-map'].listeners.click({clientX:1,clientY:1,stopPropagation(){},preventDefault(){}});
  await Promise.resolve();await Promise.resolve();
  assert.equal(sent.at(-1).action,'place');assert.equal(sent.at(-1).x,25);assert.equal(sent.at(-1).z,15);
  const roundTwo=state(2,[mark(0,1)],2);pings.snapshot(roundTwo);pings.controls('map',false);sandbox.window.whugaSeats=null;
  await frame(roundTwo);assert.equal(sent.at(-1).round,2);assert.equal(sent.at(-1).seq,1,'new round resets local receipt sequence');
  const fresh=state(2,[mark(0,7)],2);pings.snapshot(fresh);pings.controls('map',false);
  pings.draw(ctx,fresh,players[2],true);
  pings.snapshot(state(2,[mark(0,7)],2));
  const callbacks=raf;raf=[];callbacks.forEach(f=>f());await Promise.resolve();await Promise.resolve();
  assert.equal(sent.at(-1).id,7,'a newer snapshot of the same live marker must not starve its render receipt');
  // Camera changes between drawing and the delivery rAF cannot reclassify the
  // old bitmap as visible. Only the next draw at the new projection can count.
  let cameraU=2;
  sandbox.window.whugaSeats={mapOutput:()=>({u:cameraU,v:.5})};
  const movingCamera=state(2,[mark(0,8)],2);pings.snapshot(movingCamera);pings.controls('map',false);
  pings.draw(ctx,movingCamera,players[2],true);cameraU=.5;
  let queued=raf;raf=[];queued.forEach(f=>f());await Promise.resolve();await Promise.resolve();
  assert.ok(!sent.some(c=>c.action==='display'&&c.id===8),'camera moves offscreen point onscreen before paint: old bitmap must not report display');
  await frame(movingCamera);assert.equal(sent.at(-1).id,8,'a fresh draw after camera movement may report display');
  const movedVisible=state(2,[mark(0,9)],2);pings.snapshot(movedVisible);pings.controls('map',false);
  pings.draw(ctx,movedVisible,players[2],true);cameraU=.6;
  queued=raf;raf=[];queued.forEach(f=>f());await Promise.resolve();await Promise.resolve();
  assert.ok(!sent.some(c=>c.action==='display'&&c.id===9),'changed projection is conservatively deferred even when both points are onscreen');
  await frame(movedVisible);assert.equal(sent.at(-1).id,9);
  const resized=state(2,[mark(0,10)],2);pings.snapshot(resized);pings.controls('map',false);
  pings.draw(ctx,resized,players[2],true);canvas.width+=1;
  queued=raf;raf=[];queued.forEach(f=>f());await Promise.resolve();await Promise.resolve();
  assert.ok(!sent.some(c=>c.action==='display'&&c.id===10),'canvas resize clears old bitmap and must not report display');
  await frame(resized);assert.equal(sent.at(-1).id,10);
  for(const team of [0,1]){
    const world={width:100,depth:60},point={x:23,z:47},uv=pings.project(point,world,team),rect={left:0,top:0,width:400,height:240};
    const back=pings.unproject(uv.u*400,uv.v*240,rect,world,team);
    assert.ok(Math.abs(back.x-point.x)<1e-10&&Math.abs(back.z-point.z)<1e-10,'red/blue projection round trip');
  }
  console.log('PASS field pings: actual visibility, explicit ack, per-seat receipts, replacement, offline, new round, red/blue, zoom, armed state');
})().catch(e=>{console.error(e);process.exitCode=1;});
