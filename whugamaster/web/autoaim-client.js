'use strict';

// Transport for observations from the local game. It has no game-input or firing API.
(function(root,factory) {
  const Client=factory(root);
  if(typeof module==='object' && module.exports)module.exports=Client;
  else root.WhugaAutoAimClient=Client;
})(typeof globalThis!=='undefined'?globalThis:this,function(root) {
  const finite=value=>typeof value==='number' && Number.isFinite(value);
  const fields=(value,names)=>Object.fromEntries(names.map(name=>[name,value[name]]));
  function observationCopy(value) {
    if(!value || !finite(value.time) || value.time<0 || !value.camera || !Array.isArray(value.armors) ||
       !finite(value.yaw) || !finite(value.pitch) || !Array.isArray(value.observer?.position) ||
       value.observer.position.length!==3 || !value.observer.position.every(finite))throw Error('游戏观测不完整。');
    const camera=fields(value.camera,['width','height','fx','fy','cx','cy']);
    if(!Object.values(camera).every(finite))throw Error('游戏镜头参数不正确。');
    const armors=value.armors.map(armor=>{
      if(!armor || !Array.isArray(armor.points) || armor.points.length!==4 ||
         !armor.points.every(point=>Array.isArray(point) && point.length===2 && point.every(finite)))throw Error('板面四角不正确。');
      if(!['red','blue'].includes(armor.color) || !['small','big'].includes(armor.type) ||
         !Number.isInteger(armor.number) || !finite(armor.width) || !finite(armor.height))throw Error('板面类别或尺寸不正确。');
      return {...fields(armor,['color','number','type','width','height']),points:armor.points.map(point=>point.slice())};
    });
    return {schema:'whuga-observation-v1',time:value.time,camera,yaw:value.yaw,pitch:value.pitch,
      armors,observer:{position:value.observer.position.slice()}};
  }
  function randomSession() {
    const bytes=new Uint8Array(16);root.crypto.getRandomValues(bytes);
    return Array.from(bytes,byte=>byte.toString(16).padStart(2,'0')).join('');
  }
  class WhugaAutoAimClient {
    constructor(options={}) {
      this.fetch=options.fetch || root.fetch.bind(root);
      this.clock=options.clock || (()=>root.performance.now());
      this.makeSession=options.makeSession || randomSession;
      this.setTimer=options.setTimeout || root.setTimeout.bind(root);
      this.clearTimer=options.clearTimeout || root.clearTimeout.bind(root);
      this.beacon=options.sendBeacon || (root.navigator?.sendBeacon ? root.navigator.sendBeacon.bind(root.navigator) : null);
      this.onResult=options.onResult || (()=>{});
      this.onStatus=options.onStatus || (()=>{});
      this.maxAgeMs=options.maxAgeMs ?? 150;
      this.timeoutMs=options.timeoutMs ?? 2000;
      if(!finite(this.maxAgeMs) || this.maxAgeMs<=0 || !finite(this.timeoutMs) || this.timeoutMs<=0)throw Error('Invalid client time limits');
      this._generation=0;this._sequence=0;this._session=null;this._identity=null;
      this._lastTime=-Infinity;this._needsReset=true;this._flight=null;this._closed=false;
      this._state={status:'waiting',message:'等待观测'};
    }
    get busy(){return this._flight!==null;}
    get state(){return {...this._state};}
    get closed(){return this._closed;}
    _status(status,message,extra={}) {
      this._state={status,message,...extra};this.onStatus(this.state);
    }
    _release(session,beacon=false) {
      if(!session)return;
      const body=JSON.stringify({session,game:true});
      let timer;
      try {
        if(beacon && this.beacon && this.beacon('/api/aim/close',new Blob([body],{type:'application/json'})))return;
        // A separate, bounded request; never share the observation's abort signal.
        const controller=new AbortController();
        timer=this.setTimer(()=>controller.abort(),this.timeoutMs);
        Promise.resolve(this.fetch('/api/aim/close',{method:'POST',headers:{'Content-Type':'application/json'},
          body,keepalive:true,signal:controller.signal})).catch(()=>{}).finally(()=>this.clearTimer(timer));
      }catch(_){this.clearTimer(timer); /* The host also expires abandoned game sessions. */ }
    }
    _invalidate(status,message,beacon=false) {
      const session=this._session;
      if(this._identity!==null || session!==null) {
        this._generation++;this._identity=null;this._session=null;this._lastTime=-Infinity;this._needsReset=true;
      }
      if(this._flight)this._flight.cancelled=true;
      this._release(session,beacon);
      if(this._state.status!==status || this._state.message!==message)this._status(status,message);
    }
    suspend() {
      if(this._closed)return;
      // Let an in-flight POST settle, then close its session again. Aborting here
      // could hide a response from a worker created after the first close request.
      this._invalidate('suspended','镜头跟随已暂停');
    }
    close() {
      if(this._closed)return;
      this._closed=true;this._invalidate('closed','镜头跟随已关闭',true);
    }
    async step(frame) {
      if(this._closed)return null;
      let context,identity,input,capturedAt;
      try {
        if(!frame || typeof frame.token!=='string' || !frame.token || !Number.isInteger(frame.round) ||
           !Number.isInteger(frame.lifeId))throw Error('游戏席位信息不完整。');
        context={token:frame.token,round:frame.round,lifeId:frame.lifeId,viewKey:String(frame.viewKey ?? '')};
        identity=JSON.stringify(context);
        if(this._identity!==null && identity!==this._identity)this._invalidate('suspended','场景已改变，重新获取目标');
        if(this.busy)return null;
        if(frame.isCurrent && !frame.isCurrent()){this.suspend();return null;}
        input=observationCopy(frame.observation);
        if(identity===this._identity && input.time<=this._lastTime)return null;
        capturedAt=frame.now ?? this.clock();
        if(!finite(capturedAt) || capturedAt>this.clock()+1)throw Error('观测时钟不一致。');
        if(this.clock()-capturedAt>this.maxAgeMs) {
          this._status('stale','观测已过期，等待新帧');return null;
        }
        if(this._session===null) {
          this._session=this.makeSession();
          if(!/^[a-f0-9]{32}$/.test(this._session))throw Error('无法建立游戏跟随会话。');
          this._identity=identity;this._lastTime=-Infinity;this._needsReset=true;
        }
      }catch(error){this._invalidate('error',error.message || String(error));return null;}
      const generation=this._generation,session=this._session,sequence=++this._sequence;
      Object.assign(input,{session,seq:sequence,reset:this._needsReset});
      const body=JSON.stringify({token:context.token,round:context.round,lifeId:context.lifeId,observation:input});
      const flight={generation,session,sequence,cancelled:false,timedOut:false,controller:new AbortController()};
      this._flight=flight;this._lastTime=input.time;
      this._status('processing','正在处理观测');
      let timer;
      // Start the POST now. Deferring fetch to a microtask puts it AFTER the
      // rest of game.js's synchronous main/secondary/map draws in this frame.
      const wire=(async()=>{const response=await this.fetch('/api/aim/game',{method:'POST',cache:'no-store',
        headers:{'Content-Type':'application/json'},body,signal:flight.controller.signal});
          const output=await response.json();
          if(!response.ok || output?.error){
            const error=Error(output?.error || '游戏算法请求失败。');
            error.staleObservation=output?.code==='stale_observation';throw error;
          }
          return output;
        })();
      // Always observe the underlying request, even when the deadline wins.
      const settled=()=>{
        if(this._flight===flight)this._flight=null;
        if(flight.cancelled || flight.timedOut || this._generation!==generation || this._closed)this._release(session,this._closed);
      };
      wire.then(settled,settled);
      try {
        const deadline=new Promise((_,reject)=>{timer=this.setTimer(()=>{
          flight.timedOut=true;flight.controller.abort();reject(Error('游戏算法响应超时，请重新开启镜头跟随。'));
        },this.timeoutMs);});
        const output=await Promise.race([wire,deadline]);
        if(flight.cancelled || generation!==this._generation || session!==this._session || this._closed)return null;
        if(frame.isCurrent && !frame.isCurrent()){this.suspend();return null;}
        if(!output || output.seq!==sequence || output.time!==input.time || typeof output.valid!=='boolean' ||
           typeof output.status!=='string' || output.valid && (!finite(output.yaw) || !finite(output.pitch)))
          throw Error('算法结果与当前观测不对应。');
        const ageMs=this.clock()-capturedAt;
        this._needsReset=false;
        if(ageMs>this.maxAgeMs) {
          this._status('stale','处理结果已过期，等待新帧',{ageMs});return null;
        }
        const messages={detecting:'正在确认目标',tracking:'正在跟踪',temp_lost:'目标短暂丢失',lost:'等待目标'};
        this._status(output.status,messages[output.status] || output.status,{ageMs});
        if(flight.cancelled || generation!==this._generation || session!==this._session || this._closed)return null;
        if(frame.isCurrent && !frame.isCurrent()){this.suspend();return null;}
        const meta={...context,context:{...context},session,seq:sequence,time:input.time,ageMs};
        this.onResult(output,meta);return output;
      }catch(error) {
        if(error.staleObservation && !flight.cancelled && generation===this._generation && !this._closed) {
          this._needsReset=true;this._status('stale','画面已过期，等待新观测');return null;
        }
        if(!flight.cancelled && generation===this._generation && session===this._session && !this._closed)
          this._invalidate('error',error.message || String(error));
        return null;
      }finally{this.clearTimer(timer);}
    }
  }
  return WhugaAutoAimClient;
});
