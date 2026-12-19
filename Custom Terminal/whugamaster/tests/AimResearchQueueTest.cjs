'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {ResearchClockV2}=require('./aim-research-clock-v2.cjs');
const packet=n=>({seq:n,time:n/100,prediction:{delaySeconds:0}});let checks=0;
const q=new ResearchClockV2({hz:100,mode:'measured'});
const old=q.capture(packet(0),0,80),fresh=q.capture(packet(1),1,10);
q.arrive(fresh);assert.equal(q.start(2).packet.seq,1);checks++;
q.complete({seq:1},30);q.arrive(old);assert.equal(q.stats.staleArrivals,1);checks++;
assert.equal(q.take(4),null);assert.equal(q.take(5).response.seq,1);checks+=2;
q.arrive(q.capture(packet(3),3));q.arrive(q.capture(packet(2),2));assert.equal(q.start(8).packet.seq,3);checks++;
const sample=(policy)=>{
  const waiting=[],arrivals=[],delivered=[];let active=null,last=-1,dropped=0;
  for(let tick=0;tick<1000;tick++){
    if(tick<800){const capture=tick,arrival=tick+(tick%19===0?25:2);arrivals.push({capture,arrival});}
    arrivals.sort((a,b)=>a.arrival-b.arrival);
    while(arrivals.length&&arrivals[0].arrival<=tick){const item=arrivals.shift();
      if(policy==='latest'){
        if(item.capture<=last||(waiting.length&&item.capture<=waiting[0].capture)){dropped++;continue;}
        dropped+=waiting.length;waiting.splice(0,waiting.length,item);
      }else waiting.push(item);
    }
    if(active&&active.due<=tick){assert.ok(tick>=active.capture);delivered.push({capture:active.capture,apply:tick,ageMs:(tick-active.capture)*10});active=null;}
    if(!active&&waiting.length){const item=waiting.shift();last=item.capture;active={...item,due:tick+(tick%100<10?8:3)};}
  }
  const ages=delivered.map(x=>x.ageMs).sort((a,b)=>a-b);return{policy,delivered:delivered.length,dropped,pending:waiting.length,
    ageP50Ms:ages[Math.floor(ages.length*.5)],ageP95Ms:ages[Math.floor(ages.length*.95)],sequenceMonotone:delivered.every((x,i)=>!i||x.capture>delivered[i-1].capture)};
};
const fifo=sample('fifo'),latest=sample('latest');
assert.ok(latest.ageP95Ms<fifo.ageP95Ms);assert.ok(latest.sequenceMonotone);assert.ok(latest.pending<=1);checks+=3;
const real=new ResearchClockV2({mode:'realtime'});
real.arrive(real.capture(packet(0),0));real.start(0);real.complete({seq:0},.3792,0);
assert.equal(real.take(0),null);assert.equal(real.take(1).dueTick,1);checks+=2;
real.arrive(real.capture(packet(1),2));real.start(2);real.complete({seq:1},.3792,4);
assert.equal(real.take(3),null);assert.equal(real.take(4).dueTick,4);checks+=2;
const report={passed:true,checks,scope:'scheduler model, 100Hz captures with 30/80ms declared service and occasional transport reorder; zero projectiles',
  meaning:'latest bounds queue age; not an auto-aim accuracy result; A3 only discards old arrivals, no filter rollback',cases:[fifo,latest]};
if(process.argv[2]){fs.mkdirSync(path.dirname(process.argv[2]),{recursive:true});fs.writeFileSync(process.argv[2],JSON.stringify(report,null,2)+'\n');}
console.log(JSON.stringify(report));
