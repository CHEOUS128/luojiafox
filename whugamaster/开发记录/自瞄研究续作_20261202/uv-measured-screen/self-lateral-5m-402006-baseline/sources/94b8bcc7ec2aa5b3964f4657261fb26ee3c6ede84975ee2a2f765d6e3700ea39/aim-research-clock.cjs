'use strict';
// Causal single-server scheduler. Costs are measured durations, never truth.
class ResearchClock {
  constructor({hz=60,transportMs=0,extraComputeMs=0,mode='measured'}={}) {
    if(!['fixed','measured','realtime'].includes(mode))throw Error('Invalid clock mode');
    for(const n of [hz,transportMs,extraComputeMs])if(!Number.isFinite(n)||n<0)throw Error('Invalid clock setting');
    if(hz===0)throw Error('Invalid tick frequency');
    Object.assign(this,{hz,transportMs,extraComputeMs,mode});
    this.pending=null;this.active=null;this.ready=null;
    this.stats={captured:0,replaced:0,started:0,completed:0,delivered:0};
  }
  capture(packet,tick) {
    this.stats.captured++;
    const item={packet:structuredClone(packet),captureTick:tick,arrivalTick:tick+Math.ceil(this.transportMs*this.hz/1000-1e-10)};
    // Transport is a separate queue; pending replacement occurs on arrival.
    return item;
  }
  arrive(item) {if(this.pending)this.stats.replaced++;this.pending=item;}
  start(tick) {
    if(this.active||this.ready||!this.pending||this.pending.arrivalTick>tick)return null;
    const item=this.pending;this.pending=null;this.active={...item,startTick:tick};this.stats.started++;
    const packet=structuredClone(item.packet);
    packet.prediction.delaySeconds=(tick-item.captureTick)/this.hz;
    this.active.packet=packet;
    return {packet,startTick:tick,captureTick:item.captureTick};
  }
  complete(response,wallMs,wallReadyTick=null) {
    if(!this.active||!Number.isFinite(wallMs)||wallMs<0)throw Error('Unexpected completion');
    const serviceMs=(this.mode==='fixed'?0:wallMs)+this.extraComputeMs;
    const due=this.mode==='realtime'?Math.max(this.active.startTick,wallReadyTick)+Math.ceil(this.extraComputeMs*this.hz/1000-1e-10):
      this.active.startTick+Math.ceil(serviceMs*this.hz/1000-1e-10);
    this.ready={...this.active,response,wallMs,serviceMs,dueTick:due};
    this.active=null;this.stats.completed++;
  }
  take(tick) {if(!this.ready||tick<this.ready.dueTick)return null;const result={...this.ready,applyTick:tick};this.ready=null;this.stats.delivered++;return result;}
}
module.exports={ResearchClock};
