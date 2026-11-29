'use strict';

// Local game view controller. Worker angles already contain the game's ballistic
// lead; this module only changes how the displayed camera approaches those angles.
(function(root,factory) {
  const Controller=factory();
  if(typeof module==='object' && module.exports)module.exports=Controller;
  else root.WhugaAimControl=Controller;
})(typeof globalThis!=='undefined'?globalThis:this,function() {
  const finite=value=>typeof value==='number' && Number.isFinite(value);
  const clamp=(value,min,max)=>Math.max(min,Math.min(max,value));
  const wrap=value=>Math.atan2(Math.sin(value),Math.cos(value));
  const distance=(a,b)=>Math.hypot(wrap(a.yaw-b.yaw),a.pitch-b.pitch);
  const approach=(value,target,amount)=>value+clamp(target-value,-amount,amount);
  const radians=degrees=>degrees*Math.PI/180;

  class WhugaAimControl {
    constructor(options={}) {
      this.options={pitchOffset:0,pitchLimit:radians(75),maxSpeed:radians(180),maxAcceleration:radians(900),
        gain:16,maxHoldAge:.18,maxResultAge:.4,fullStrengthAge:.08,maxAcquireAngle:radians(65),
        jumpAngle:radians(25),maxTargetRate:radians(120),jumpAgreement:radians(8),jumpConfirmAge:.04,
        observedRateBlend:0,observedRateSeconds:.06,
        ...options};
      for(const [key,value] of Object.entries(this.options)) {
        if(!finite(value) || (key==='observedRateBlend' ? value<0||value>1 : key!=='pitchOffset' && value<=0))throw Error('Invalid game aim control option: '+key);
      }
      if(this.options.fullStrengthAge>=Math.min(this.options.maxHoldAge,this.options.maxResultAge))throw Error('Invalid game aim control freshness limits');
      this.reset();
    }
    get active(){return this._state.active;}
    get state(){return {...this._state};}
    reset(reason='waiting') {
      this._target=null;this._pending=null;this._coast=null;this._acquiring=false;
      this._velocity={yaw:0,pitch:0};this._lastAcceptedAt=null;this._planHistory=null;
      this._state={active:false,mode:'manual',reason,weight:0};
      return this.state;
    }
    _age(now) {
      const age=this._target.age+Math.max(0,now-this._target.receivedAt)/1000;
      return this._coast ? Math.max(age,this._coast.age+Math.max(0,now-this._coast.at)/1000) : age;
    }
    // now and meta.ageMs use the browser's monotonic millisecond clock. Only
    // lastMatchAge is a worker-provided duration in seconds; output.time is unused.
    accept(output,now,meta={}) {
      if(!finite(now) || !finite(meta.ageMs ?? 0) || (meta.ageMs ?? 0)<0)return this.reset('invalid_clock');
      if(this._lastAcceptedAt!==null && now<this._lastAcceptedAt)return this.state;
      const status=output?.status;
      if(!output?.valid || output.planControl===false || output.controlEligible===false ||
         !['tracking','temp_lost'].includes(status) || !finite(output.yaw) || !finite(output.pitch)) {
        return this.reset(status==='detecting'?'confirming':status || 'invalid_result');
      }
      const matchAge=output.lastMatchAge ?? 0;
      if(!finite(matchAge) || matchAge<0)return this.reset('invalid_match_age');
      // The Host has already advanced the target by predictionDelaySeconds,
      // including projection/request time. Only the uncompensated remainder is
      // old control data; counting the whole capture age twice rejects fresh plans.
      const compensated=finite(output.predictionDelaySeconds)?clamp(output.predictionDelaySeconds,0,.5):0;
      const age=matchAge+Math.max(0,(meta.ageMs ?? 0)/1000-compensated);
      if(age>=(status==='temp_lost'?this.options.maxHoldAge:this.options.maxResultAge))return this.reset('stale');
      if(status==='temp_lost') {
        // A missing frame cannot acquire a target or replace its last reliable
        // predicted direction. Its age also cannot refresh an older match.
        this._planHistory=null;
        if(!this.active || !this._target)return this.reset('waiting');
        this._coast={at:now,age:Math.max(age,this._age(now))};
        this._lastAcceptedAt=now;
        this._state={active:true,mode:'coasting',reason:'short_loss',weight:this._state.weight};
        return this.state;
      }
      if(output.matchedThisFrame===false)return this.reset('unmatched');
      const target={yaw:wrap(output.yaw),pitch:clamp(output.pitch+this.options.pitchOffset,
        -this.options.pitchLimit,this.options.pitchLimit),receivedAt:now,age};
      target.rate={yaw:finite(output.yawRate)?clamp(output.yawRate,-this.options.maxSpeed,this.options.maxSpeed):0,
        pitch:finite(output.pitchRate)?clamp(output.pitchRate,-this.options.maxSpeed,this.options.maxSpeed):0};
      target.originalInputs=output.inputProfile==='competition-observation-v1';
      const planningTime=finite(output.planningTime)?output.planningTime:
        finite(output.time)?output.time+compensated:NaN;
      const history=this._planHistory;
      const sample={yaw:target.yaw,pitch:target.pitch,time:planningTime,
        number:output.number,panel:output.selectedArmor,filtered:null};
      // Do not carry momentum from a stale lock into a newly acquired one.
      if(this._target && this._age(now)>=this.options.maxResultAge)this.reset('stale');
      if(this._target && this.active) {
        const elapsed=Math.max(0,now-this._target.receivedAt)/1000;
        const limit=this.options.jumpAngle+this.options.maxTargetRate*Math.min(elapsed,.12);
        if(distance(target,this._target)>limit) {
          const consistent=this._pending && distance(target,this._pending.target)<=
            this.options.jumpAgreement+this.options.maxTargetRate*Math.max(0,now-this._pending.at)/1000;
          if(!consistent)this._pending={target,at:now};
          if(!consistent || (now-this._pending.at)/1000<this.options.jumpConfirmAge) {
            this._state={active:true,mode:'rechecking',reason:'direction_jump',weight:this._state.weight};
            return this.state;
          }
        }
      } else {
        this._velocity={yaw:0,pitch:0};this._acquiring=true;
      }
      // Estimate only from accepted command angles and their algorithm times.
      // This adds no engine translation/velocity or target identity input.
      const elapsed=history?planningTime-history.time:NaN;
      if(target.originalInputs && this.options.observedRateBlend>0 && history &&
         finite(elapsed)&&elapsed>=.015&&elapsed<=.25&&
         history.number===sample.number&&history.panel===sample.panel&&
         distance(target,history)<=this.options.jumpAngle) {
        const alpha=1-Math.exp(-elapsed/this.options.observedRateSeconds),filtered={};
        for(const axis of ['yaw','pitch']) {
          const difference=axis==='yaw'?wrap(sample[axis]-history[axis]):sample[axis]-history[axis];
          const measured=clamp(difference/elapsed,-this.options.maxTargetRate,this.options.maxTargetRate);
          filtered[axis]=history.filtered?history.filtered[axis]+alpha*(measured-history.filtered[axis]):measured;
          target.rate[axis]=clamp(target.rate[axis]*(1-this.options.observedRateBlend)+
            filtered[axis]*this.options.observedRateBlend,-this.options.maxSpeed,this.options.maxSpeed);
        }
        sample.filtered=filtered;
      }
      this._planHistory=target.originalInputs&&finite(planningTime)?sample:null;
      this._target=target;this._pending=null;this._coast=null;this._lastAcceptedAt=now;
      this._state={active:true,mode:this._acquiring?'acquiring':'tracking',reason:'matched',weight:1};
      return this.state;
    }
    step(current,dt,now) {
      if(!current || !finite(current.yaw) || !finite(current.pitch) || !finite(dt) || dt<0 || !finite(now))
        throw Error('Invalid game camera step');
      const view={yaw:wrap(current.yaw),pitch:clamp(current.pitch,-this.options.pitchLimit,this.options.pitchLimit)};
      if(!this.active || !this._target)return {...view,...this.state};
      const age=this._age(now);
      const deadline=this._coast?this.options.maxHoldAge:this.options.maxResultAge;
      if(age>=deadline) {
        this.reset('stale');return {...view,...this.state};
      }
      if(this._acquiring && distance(view,this._target)>this.options.maxAcquireAngle) {
        this.reset('outside_capture');return {...view,...this.state};
      }
      const weight=clamp(this._coast ? 1-age/this.options.maxHoldAge :
        (deadline-age)/(deadline-this.options.fullStrengthAge),0,1);
      // Bounded integration prevents a slow or backgrounded animation frame from
      // applying a large accumulated rotation. Acceleration also bounds reversal.
      let remaining=Math.min(dt,.1);
      while(remaining>1e-9) {
        const delta=Math.min(remaining,1/120);
        const midpoint=now-(remaining-delta/2)*1000;
        remaining-=delta;
        for(const axis of ['yaw','pitch']) {
          const rate=this._coast?0:this._target.rate[axis];
          // Compare the moving reference and the camera at the same substep
          // midpoint. Reusing the frame's final time in every substep made a
          // constant-speed reference pull the camera ahead of its actual time.
          const extrapolation=this._coast?0:Math.min(.12,Math.max(0,midpoint-this._target.receivedAt)/1000+
            (this._target.originalInputs?this._target.age:0));
          const goal=this._target[axis]+rate*extrapolation;
          const before=this._velocity[axis];
          const cameraMidpoint=view[axis]+before*delta/2;
          const error=axis==='yaw'?wrap(goal-cameraMidpoint):goal-cameraMidpoint;
          const acceleration=this.options.maxAcceleration;
          const stoppingSpeed=Math.sqrt(2*acceleration*Math.abs(error));
          const desired=clamp((rate+error*this.options.gain)*weight,
            -Math.min(this.options.maxSpeed*weight,Math.abs(rate)+stoppingSpeed),Math.min(this.options.maxSpeed*weight,Math.abs(rate)+stoppingSpeed));
          const after=approach(before,desired,acceleration*delta);
          view[axis]+=(before+after)*delta/2;this._velocity[axis]=after;
        }
        view.yaw=wrap(view.yaw);
        const boundedPitch=clamp(view.pitch,-this.options.pitchLimit,this.options.pitchLimit);
        if(boundedPitch!==view.pitch)this._velocity.pitch=0;
        view.pitch=boundedPitch;
      }
      this._acquiring=false;
      this._state={...this._state,active:true,weight,mode:this._coast?'coasting':this._pending?'rechecking':'tracking'};
      return {...view,...this.state};
    }
  }
  return WhugaAimControl;
});
