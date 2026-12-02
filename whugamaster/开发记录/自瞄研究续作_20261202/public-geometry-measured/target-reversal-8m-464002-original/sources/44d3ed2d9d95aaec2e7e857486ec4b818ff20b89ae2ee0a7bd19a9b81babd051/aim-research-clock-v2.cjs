'use strict';
const {ResearchClock}=require('./aim-research-clock.cjs');
// A bounded latest-frame queue for transport that may arrive out of order.
// Only acquisition timestamps/order decide staleness; no scene truth is read.
class ResearchClockV2 extends ResearchClock {
  constructor(options={}){super(options);this.newestStartedTick=-Infinity;this.stats.staleArrivals=0;}
  capture(packet,tick,transportMs=this.transportMs){
    if(!Number.isFinite(transportMs)||transportMs<0)throw Error('Invalid packet transport delay');
    const item=super.capture(packet,tick);item.arrivalTick=tick+Math.ceil(transportMs*this.hz/1000-1e-10);return item;
  }
  arrive(item){
    if(item.captureTick<=this.newestStartedTick || (this.pending&&item.captureTick<=this.pending.captureTick)){
      this.stats.staleArrivals++;return;
    }
    super.arrive(item);
  }
  start(tick){const item=super.start(tick);if(item)this.newestStartedTick=item.captureTick;return item;}
  complete(response,wallMs,wallReadyTick=null){
    super.complete(response,wallMs,wallReadyTick);
    // Both the wall completion and the measured service lower bound must hold.
    // A host's early tick or timer rounding must never erase a short RPC.
    if(this.mode==='realtime')this.ready.dueTick=Math.max(this.ready.dueTick,
      this.ready.startTick+Math.ceil(this.ready.serviceMs*this.hz/1000-1e-10));
  }
}
module.exports={ResearchClockV2};
