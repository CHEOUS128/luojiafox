'use strict';
const assert=require('node:assert/strict'),{ResearchClock}=require('./aim-research-clock.cjs');
const packet=n=>({seq:n,time:n/60,prediction:{speed:22,gravity:9.7833,delaySeconds:0},armors:[]});
let checks=0;
for(const mode of ['fixed','measured']) {
  const q=new ResearchClock({mode,transportMs:20,extraComputeMs:100});
  const source=packet(0),frame=q.capture(source,0);source.seq=999;
  assert.equal(frame.arrivalTick,2);assert.equal(frame.packet.seq,0);checks+=2;
  q.arrive(frame);assert.equal(q.start(1),null);checks++;
  const started=q.start(2);assert.equal(started.packet.prediction.delaySeconds,2/60);checks++;
  q.arrive(q.capture(packet(3),3));q.arrive(q.capture(packet(4),4));
  q.complete({seq:0},20);
  const due=mode==='fixed'?8:10;
  assert.equal(q.take(due-1),null);assert.equal(q.start(due-1),null);checks+=2;
  const done=q.take(due);assert.equal(done.captureTick,0);assert.equal(done.applyTick,due);checks+=2;
  assert.equal(done.packet.prediction.delaySeconds,2/60);checks++;
  assert.equal(q.start(due).packet.seq,4);assert.equal(q.stats.replaced,1);checks+=2;
}
const live=new ResearchClock({mode:'realtime',extraComputeMs:100});live.arrive(live.capture(packet(0),0));live.start(0);live.complete({},50,3);
assert.equal(live.take(8),null);assert.equal(live.take(9).dueTick,9);checks+=2;
assert.throws(()=>new ResearchClock({transportMs:-1}));checks++;
const report={passed:true,checks,meaning:'measured work and injected delay cannot publish into capture time; pending frames are bounded'};
if(process.argv[2])require('node:fs').writeFileSync(process.argv[2],JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify(report));
