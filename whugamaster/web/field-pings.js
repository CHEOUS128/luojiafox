'use strict';
(() => {
  const el = id => document.getElementById(id);
  const place = el('ping-place'), responses = el('ping-responses'), status = el('ping-status');
  const canvas = el('large-map'), toast = el('ping-toast');
  const mini=el('mini'),miniPlace=el('mini-ping');
  let state = null, send = null, sequence = 0, pending = null, armed = false;
  let stamp = 0, view = '', offline = false, signature = '', toastUntil = 0, errorUntil = 0;
  const displaySent = new Set();
  let drawReceipt = 0;
  const markKey = mark => mark.slot+':'+mark.id;
  const roleName = role => ({1:'重装 1',3:'步兵 3',4:'步兵 4',7:'哨兵 7'})[role] || '队友';
  const person = slot => {
    const p=state?.players.find(p=>p.slot===slot);
    return p ? (p.team?'蓝':'红')+p.role : '队友';
  };
  const age = mark => mark.ageMs + performance.now() - stamp;
  // The canvas uses object-fit:contain. Use the visible field, not its CSS box.
  function mapRect(node) {
    const box=node.getBoundingClientRect(), scale=Math.min(box.width/node.width,box.height/node.height);
    const width=node.width*scale,height=node.height*scale;
    return {left:box.left+(box.width-width)/2,top:box.top+(box.height-height)/2,width,height};
  }
  const orient = (value,team) => team===1 ? 1-value : value;
  function project(p,world,team) {
    return {u:orient(p.x/world.width,team),v:orient(p.z/world.depth,team)};
  }
  function unproject(clientX,clientY,rect,world,team) {
    if(!rect.width || !rect.height) return null;
    const u=(clientX-rect.left)/rect.width,v=(clientY-rect.top)/rect.height;
    return (u<0 || u>1 || v<0 || v>1) ? null : {x:orient(u,team)*world.width,z:orient(v,team)*world.depth};
  }
  function announce(text,ms=3000) {
    toast.textContent=text;
    toastUntil=performance.now()+ms;
  }
  function cancel() {
    const wasArmed=armed;
    if(armed===mini && toast.textContent==='点击小地图落点 · Esc 取消'){toast.textContent='';toastUntil=0;}
    armed=false;
    place.setAttribute('aria-pressed','false');
    miniPlace.setAttribute('aria-pressed','false');
    mini.classList.remove('ping-armed');
    canvas.classList.remove('ping-armed');
    if(!errorUntil) status.textContent='';
    return !!wasArmed;
  }
  function reset() {
    state=null;pending=null;sequence=0;toastUntil=errorUntil=0;
    displaySent.clear(); if(drawReceipt) cancelAnimationFrame(drawReceipt); drawReceipt=0;
    signature='';toast.textContent='';responses.replaceChildren();cancel();
  }
  function snapshot(next) {
    if(!state || state.round!==next.round || state.me!==next.me || state.phase!==next.phase) reset();
    const prev=state?.teamPings.marks || [];
    state=next;stamp=performance.now();
    const active=new Set(next.teamPings.marks.map(markKey));
    for(const key of displaySent) if(!active.has(key)) displaySent.delete(key);
    sequence=Math.max(sequence,next.teamPings.seq);
    for(const mark of next.teamPings.marks) {
      const old=prev.find(p=>p.id===mark.id && p.slot===mark.slot);
      if(!old && mark.ageMs<3000) {
        announce((mark.slot===next.me?'你':person(mark.slot))+'标记了一处位置',3000-mark.ageMs);
      } else if(old && mark.slot===next.me) {
        const newReceipts=mark.received.filter(slot=>!old.received.includes(slot));
        if(newReceipts.length) announce(newReceipts.map(person).join('、')+' 已收到你的标点');
      }
    }
  }
  async function action(type, fields) {
    if(pending || offline || !state || state.phase!=='playing') return;
    const command={action:type,round:state.round,seq:++sequence,...fields};
    pending=command;
    if(type!=='display') {errorUntil=0;cancel();}
    try { await send(command); }
    catch (err) {
      if(type==='display') displaySent.delete(fields.slot+':'+fields.id);
      else if(pending===command) {
        status.textContent=err.status ? err.message : '未收到房主回复，请稍后再试';
        errorUntil=performance.now()+3000;
      }
    } finally { if(pending===command) pending=null; }
  }
  function bind(callback,onMini) {
    send=callback;
    function arm(node){
      if(armed) {cancel();return;}
      if(pending || offline || state?.phase!=='playing') return;
      armed=node;errorUntil=0;status.textContent='点击场地 · Esc 取消';
      const button=node===canvas?place:miniPlace;
      button.setAttribute('aria-pressed','true');node.classList.add('ping-armed');
      if(node===mini){onMini();announce('点击小地图落点 · Esc 取消');}
    }
    place.onclick=()=>arm(canvas);miniPlace.onclick=()=>arm(mini);
    for(const node of [canvas,mini])node.addEventListener('click',event=>{
      if(armed!==node || !state || (node===canvas ? view!=='map' : view!=='')) return;
      event.stopPropagation();event.preventDefault();
      const team=state.players.find(p=>p.slot===state.me).team;
      const rect=mapRect(node);
      const point=node===canvas && window.whugaSeats?.mapInput ? window.whugaSeats.mapInput(event.clientX,event.clientY,rect) : event;
      const location=unproject(point.clientX,point.clientY,rect,state.world,team);
      if(location) void action('place',location);
    });
  }
  function controls(currentView,disconnected) {
    view=currentView;offline=disconnected;
    const now=performance.now();
    if(toastUntil && now>=toastUntil) {toastUntil=0;toast.textContent='';}
    if(errorUntil && now>=errorUntil) {errorUntil=0;status.textContent='';}
    if(!state)return;
    const disabled=offline || !!pending || state.phase!=='playing';
    place.disabled=disabled;
    miniPlace.disabled=disabled;
    if(disabled && armed) cancel();
    place.textContent=armed===canvas?'取消标点':'标点';
    miniPlace.textContent=armed===mini?'取消标点':'标点 P';
    if(view!=='map')return;
    const marks=state.teamPings.marks.filter(mark=>age(mark)<12000);
    const key=marks.map(p=>[p.slot,p.id,(p.displayed||[]).join(','),(p.received||[]).join(',')].join('.')).join('/')+'|'+disabled+'|'+state.players.map(p=>p.slot+':'+p.online).join(',');
    if(signature===key) return;
    signature=key;
    responses.replaceChildren();
    for(const mark of marks) {
      const own=mark.slot===state.me, acknowledged=mark.received.includes(state.me);
      const button=document.createElement('button');
      button.type='button';
      button.textContent=own?'撤回我的点':(acknowledged?'已收到':'收到')+' · '+person(mark.slot);
      button.disabled=disabled || acknowledged;
      button.onclick=()=>void action(own?'withdraw':'ack',{slot:mark.slot,id:mark.id});
      responses.append(button);
      if(own) {
        const summary=document.createElement('span');
        summary.className='ping-receipts';
        summary.title='已显示：队友画面已出现标点；已收到：队友主动点了收到。';
        const me=state.players.find(p=>p.slot===state.me);
        const mates=state.players.filter(p=>p.team===me.team && p.slot!==me.slot);
        summary.textContent=mates.length ? mates.map(p=>person(p.slot)+' '+
          (mark.received.includes(p.slot)?'已收到':(mark.displayed||[]).includes(p.slot)?'已显示':p.online?'待显示':'离线')).join(' · ') : '暂无队友';
        responses.append(summary);
      }
    }
  }
  function draw(ctx,s,me,full) {
    if(!s.teamPings.marks.length) return;
    const {width:w,height:h}=ctx.canvas;
    const radius=full?7:4;
    const visible=[];
    for(const mark of s.teamPings.marks) {
      const elapsed=age(mark);
      if(elapsed>=12000) continue;
      const {u,v}=project(mark,s.world,me.team),x=u*w,y=v*h;
      const sender=s.players.find(p=>p.slot===mark.slot);
      ctx.save();
      if(elapsed<900) {
        const t=elapsed/900;
        ctx.strokeStyle='rgba(255,217,134,'+(1-t)+')';ctx.lineWidth=2;
        ctx.beginPath();ctx.arc(x,y,radius*(1+2.6*t),0,2*Math.PI);ctx.stroke();
      }
      ctx.fillStyle='#ffdc8c';ctx.strokeStyle='#282016';ctx.lineWidth=2;
      ctx.beginPath();ctx.moveTo(x,y+1);ctx.lineTo(x-radius,y-radius);ctx.lineTo(x,y-2*radius);
      ctx.lineTo(x+radius,y-radius);ctx.closePath();ctx.fill();ctx.stroke();
      const label=full?roleName(sender.role)+' · 标点':String(sender.role);
      const size=full?14:11;
      ctx.font='bold '+size+'px "Microsoft YaHei",sans-serif';ctx.textBaseline='middle';
      const tw=ctx.measureText(label).width+6;
      const left=Math.min(w-tw,Math.max(0,x+radius+2)),top=Math.max(0,Math.min(h-size-5,y-radius-size/2));
      ctx.fillStyle='#29241ee6';ctx.fillRect(left,top,tw,size+5);
      ctx.fillStyle='#ffe3a5';ctx.fillText(label,left+3,top+(size+5)/2);
      ctx.restore();
      if(mark.slot!==s.me && !(mark.displayed||[]).includes(s.me) && !displaySent.has(markKey(mark))) {
        // Capture the camera projection used by this bitmap. A wheel/near-view
        // change before the next rAF must not make an undrawn point count.
        const drawn=full && window.whugaSeats?.mapOutput ? window.whugaSeats.mapOutput(u,v) : {u,v};
        visible.push({mark,u,v,drawn:{u:drawn.u,v:drawn.v}});
      }
    }
    // Report only after drawing to the currently visible canvas. Merely receiving
    // a snapshot, drawing a hidden map, or seeing an overlay does not count.
    if(visible.length && !drawReceipt && !offline && !pending && state===s && !document.hidden) {
      drawReceipt=requestAnimationFrame(()=>{
        drawReceipt=0;
        if(offline || pending || !state || state.round!==s.round || state.me!==s.me ||
          document.hidden || !send || state.phase!=='playing')return;
        const node=ctx.canvas, rect=mapRect(node);
        if(!rect.width || !rect.height || node.width!==w || node.height!==h)return;
        const item=visible.find(p=>{
          const current=state.teamPings.marks.find(m=>m.slot===p.mark.slot && m.id===p.mark.id);
          if(!current || age(current)>=12000 || (current.displayed||[]).includes(state.me))return false;
          const currentUv=full && window.whugaSeats?.mapOutput ? window.whugaSeats.mapOutput(p.u,p.v) : p;
          const uv=p.drawn;
          if(Math.abs(currentUv.u-uv.u)>1e-7 || Math.abs(currentUv.v-uv.v)>1e-7)return false;
          const x=rect.left+uv.u*rect.width,y=rect.top+uv.v*rect.height;
          return uv.u>=0 && uv.u<=1 && uv.v>=0 && uv.v<=1 && x>=0 && y>=0 &&
            x<innerWidth && y<innerHeight && document.elementFromPoint(x,y)===node;
        });
        if(!item)return;
        const key=markKey(item.mark);
        if(displaySent.has(key))return;
        displaySent.add(key);
        void action('display',{slot:item.mark.slot,id:item.mark.id});
      });
    }
  }
  window.fieldPings={bind,reset,cancel,snapshot,controls,draw,mapRect,project,unproject,isArmed:()=>!!armed,armMini:()=>miniPlace.click()};
})();
