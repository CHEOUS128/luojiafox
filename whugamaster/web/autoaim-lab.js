'use strict';
(() => {
  const $=id=>document.getElementById(id), scene=$('scene'), overlay=$('overlay');
  const stepSeconds=.05, trialSeconds=20, bias=5*Math.PI/180;
  const ids=new Uint8Array(16);crypto.getRandomValues(ids);
  const session=Array.from(ids,n=>n.toString(16).padStart(2,'0')).join('');
  let ready=false,running=false,busy=false,epoch=0,seq=0,time=0,lastWall=0,needsReset=true;
  let yaw=0,pitch=bias,latest=null,observed=null,validCount=0,frameCount=0,errorSum=0,errorCount=0;
  const records=[];
  const wrap=x=>Math.atan2(Math.sin(x),Math.cos(x));
  const clamp=(x,a,b)=>Math.max(a,Math.min(b,x));
  const labels={lost:'目标丢失',detecting:'正在确认',tracking:'跟踪中',temp_lost:'暂时遮挡'};
  function actor(slot,x,z,team,bodyYaw) {
    return {slot,team,role:3,x:x/.126+50,z:z/(8.6/60)+30,y:0,yaw:bodyYaw,bodyYaw,
      pitch:0,roll:[0,0,0,0],groundY:0,eyeHeight:.48,bodyHeight:.62,bodyScale:2/3,
      online:true,hp:100,respawn:0,stance:'standing'};
  }
  function stateAt(t) {
    const scenario=$('scenario').value;
    const z=scenario==='move'?2.5+1.0*Math.sin(t*.8):scenario==='occlusion'?1.9*Math.cos(t*.6):1.9;
    const bodyYaw=scenario==='spin'?t*.8:0;
    return {me:0,mode:'league',world:{width:100,depth:60},center:{x:50,y:0,z:30,r:0},
      players:[actor(0,-4,0,0,0),actor(1,0,z,1,bodyYaw)],balls:[],impacts:[],structures:[]};
  }
  function clearError() {$('error').hidden=true;$('error').textContent='';}
  function fail(message) {
    running=false;$('start').textContent='继续试验';$('error').textContent=message;$('error').hidden=false;
    $('tracking').textContent='试验暂停';
  }
  function reset() {
    epoch++;running=false;time=0;needsReset=true;latest=null;observed=null;
    yaw=Math.atan2($('scenario').value==='move'?2.5:1.9,4);pitch=0;validCount=frameCount=errorSum=errorCount=0;records.length=0;
    $('start').textContent='开始试验';$('tracking').textContent='等待开始';clearError();metrics();draw();
  }
  function metrics() {
    $('frames').textContent=validCount+' / '+frameCount;
    $('time').textContent=time.toFixed(2)+' 秒';
    $('error-value').textContent=errorCount?(errorSum/errorCount).toFixed(2)+'°':'—';
  }
  function ray(y,p) {return [Math.cos(p)*Math.cos(y),Math.sin(p),Math.cos(p)*Math.sin(y)];}
  function measuredRay(armor,o) {
    const u=armor.points.reduce((s,p)=>s+p[0],0)/4,v=armor.points.reduce((s,p)=>s+p[1],0)/4;
    const right=(u-o.camera.cx)/o.camera.fx,up=-(v-o.camera.cy)/o.camera.fy;
    const f=Math.cos(o.pitch)-up*Math.sin(o.pitch),y=Math.sin(o.pitch)+up*Math.cos(o.pitch);
    const r=[f*Math.cos(o.yaw)-right*Math.sin(o.yaw),y,f*Math.sin(o.yaw)+right*Math.cos(o.yaw)];
    const length=Math.hypot(...r);return r.map(n=>n/length);
  }
  function score(output,o) {
    if(!o.armors.length)return null;
    const r=ray(output.yaw,output.pitch);
    return Math.min(...o.armors.map(a=>{const q=measuredRay(a,o);return Math.acos(clamp(r.reduce((s,n,i)=>s+n*q[i],0),-1,1))*180/Math.PI;}));
  }
  function draw() {
    if(!ready)return;
    const state=stateAt(time);
    window.whugaArena.draw(scene,state,0,yaw,1280,false,pitch);
    const w=scene.width,h=scene.height;
    if(overlay.width!==w)overlay.width=w;if(overlay.height!==h)overlay.height=h;
    const ctx=overlay.getContext('2d');ctx.clearRect(0,0,w,h);
    // Always reproject the overlay with the displayed camera, never paint stale input points.
    const o=window.whugaArena.observeMain(scene,state,yaw,pitch,false);
    ctx.strokeStyle='#80edb0';ctx.lineWidth=2;
    for(const a of o.armors){ctx.beginPath();a.points.forEach((p,i)=>{const x=(p[0]+.5)/o.camera.width*w,y=(p[1]+.5)/o.camera.height*h;i?ctx.lineTo(x,y):ctx.moveTo(x,y);});ctx.closePath();ctx.stroke();}
  }
  async function step() {
    const generation=epoch,mode=$('mode').value;
    busy=true;time=+(time+stepSeconds).toFixed(6);seq++;
    const state=stateAt(time);
    try {
      const o=window.whugaArena.observeMain(scene,state,yaw,pitch,false);
      // Whitelist is deliberate: diagnostics and scene truth never go into the worker.
      const input={schema:'whuga-observation-v1',session,seq,time,reset:needsReset,
        camera:o.camera,yaw:o.yaw,pitch:o.pitch,armors:o.armors};
      observed=o;frameCount++;
      let output;
      const started=performance.now();
      if(mode==='cpp') {
        const controller=new AbortController(),deadline=setTimeout(()=>controller.abort(),4500);
        try {
          const response=await fetch('/api/aim/step',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(input),signal:controller.signal});
          output=await response.json();if(!response.ok)throw Error(output.error||'算法未能处理本帧。');
        } finally {clearTimeout(deadline);}
        if(output.seq!==input.seq || output.time!==input.time)throw Error('算法结果与本帧时间不对应。');
        if(output.error)throw Error(output.error);
      } else if(mode==='builtin') {
        const hit=window.whugaArena.pickMain(scene,state,yaw,pitch,false);
        output={seq,time,valid:!!hit,status:hit?'tracking':'lost',yaw:hit?hit.yaw:yaw,pitch:hit?hit.pitch-bias:pitch-bias};
      } else {output={seq,time,valid:true,status:'manual',yaw,pitch:pitch-bias};}
      if(generation!==epoch)return;
      needsReset=false;latest=output;
      if(output.valid && (!Number.isFinite(output.yaw)||!Number.isFinite(output.pitch)))throw Error('算法返回了无效的镜头方向。');
      const error=output.valid?score(output,o):null;
      if(output.valid){validCount++;if(error!==null){errorSum+=error;errorCount++;}}
      if(output.valid && running && mode!=='manual') {yaw=wrap(output.yaw);pitch=clamp(output.pitch+bias,-70*Math.PI/180,75*Math.PI/180);}
      $('tracking').textContent=mode==='manual'?'手动转头':labels[output.status]||output.status||'等待结果';
      if(records.length<30000)records.push({mode,scenario:$('scenario').value,input,output,angularErrorDegrees:error,wallMilliseconds:performance.now()-started});
      if(time>=trialSeconds){running=false;$('start').textContent='再跑一轮';}
      metrics();draw();
    } catch(err) {if(generation===epoch)fail(err.name==='AbortError'?'算法响应超时，请检查房主电脑后重新开始。':err.message||String(err));}
    finally {busy=false;}
  }
  function tick(now) {
    if(ready && running && !busy && now-lastWall>=stepSeconds*1000){lastWall=now;step();}
    requestAnimationFrame(tick);
  }
  $('start').addEventListener('click',()=>{if(!ready)return;if(time>=trialSeconds&&!busy)reset();clearError();running=!running;$('start').textContent=running?'暂停':'继续试验';lastWall=performance.now();});
  $('reset').addEventListener('click',reset);
  $('mode').addEventListener('change',reset);$('scenario').addEventListener('change',reset);
  $('export').addEventListener('click',()=>{
    const blob=new Blob([JSON.stringify({schema:'whuga-camera-lab-record-v1',stepSeconds,trialSeconds,
      scope:'virtual camera tracking; ideal visible keypoints; fixed-step lockstep simulation; no real-time latency or firing evaluation',
      metric:'mean angle to nearest visible quadrilateral arithmetic center; visible observations with valid output only',records},null,2)],{type:'application/json'});
    const url=URL.createObjectURL(blob),a=document.createElement('a');a.href=url;a.download='whugamaster-camera-trial.json';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
  });
  let drag=null;
  scene.addEventListener('pointerdown',e=>{if($('mode').value==='manual'){drag=[e.clientX,e.clientY];scene.setPointerCapture(e.pointerId);}});
  scene.addEventListener('pointermove',e=>{if(!drag||$('mode').value!=='manual')return;yaw=wrap(yaw+(e.clientX-drag[0])*.003);pitch=clamp(pitch-(e.clientY-drag[1])*.003,-1.2,1.2);drag=[e.clientX,e.clientY];draw();});
  scene.addEventListener('pointerup',()=>drag=null);scene.addEventListener('pointercancel',()=>drag=null);
  window.addEventListener('resize',draw);
  window.addEventListener('pagehide',()=>navigator.sendBeacon('/api/aim/close',new Blob([JSON.stringify({session})],{type:'application/json'})));
  // Read-only diagnostics for repeatable browser checks; no hidden scene controller.
  window.whugaAimLab={get snapshot(){return {ready,running,busy,time,seq,mode:$('mode').value,scenario:$('scenario').value,
    frameCount,validCount,meanError:errorCount?errorSum/errorCount:null,latest,observation:observed,recordCount:records.length,yaw,pitch};}};
  (async()=>{
    try {
      const response=await fetch('/api/aim/status');if(!response.ok)throw Error('无法连接房主的自瞄试验服务。');
      const status=await response.json();$('connection').textContent=status.message;
      await window.whugaArena.load(true,'/autoaim-court.mesh');ready=true;$('start').disabled=false;reset();
      if(!status.available)fail('房主尚未安装算法组件。可以选择原游戏辅助或手动模式，仓库自瞄暂不可用。');
      requestAnimationFrame(tick);
    }catch(err){fail(err.message||String(err));$('connection').textContent='试验未就绪';}
  })();
})();
