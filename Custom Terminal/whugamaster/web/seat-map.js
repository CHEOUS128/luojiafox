'use strict';
// Local selection/view state only. No field position from this module is sent to aim.
(() => {
  const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
  class MapPeek {
    constructor(){this.cancel();}
    cancel(){this.started=null;}
    press(open,enabled,now){this.started=enabled&&!open?now:null;}
    release(open,now){const close=open&&this.started!==null&&now-this.started>=300;this.cancel();return close;}
  }
  class MapCamera {
    constructor(){this.reset();}
    reset(){this.zoom=1;this.u=.5;this.v=.5;this.saved=null;}
    output(u,v){return {u:(u-this.u)*this.zoom+.5,v:(v-this.v)*this.zoom+.5};}
    input(u,v){return {u:(u-.5)/this.zoom+this.u,v:(v-.5)/this.zoom+this.v};}
    limits(){const h=.5/this.zoom;this.u=clamp(this.u,h,1-h);this.v=clamp(this.v,h,1-h);}
    wheel(u,v,delta){
      const before=this.input(u,v);this.zoom=clamp(this.zoom*(delta<0?1.2:1/1.2),1,4);
      this.u=before.u-(u-.5)/this.zoom;this.v=before.v-(v-.5)/this.zoom;this.limits();
    }
    near(u,v){if(!this.saved)this.saved={zoom:this.zoom,u:this.u,v:this.v};this.zoom=Math.max(2,this.zoom);this.u=u;this.v=v;this.limits();}
    restore(){if(this.saved){Object.assign(this,this.saved);this.saved=null;}else this.reset();}
  }
  function peerState(p,networkAgeMs,frameAgeMs=Infinity){
    const positionAge=Math.max(0,networkAgeMs)+Math.max(0,Number(p.positionAgeMs)||0);
    const hasPosition=!!p.online&&Number.isFinite(p.x)&&Number.isFinite(p.z)&&p.hp>0&&p.respawn<=0;
    const videoReady=!!p.online&&networkAgeMs<=1400&&p.hp>0&&!p.heatLocked;
    return {
      positionAge,hasPosition:hasPosition&&positionAge<10000,stale:positionAge>=3000,
      position:!p.online?'位置未知':!hasPosition?'位置待更新':positionAge>=3000?'位置过期':'位置当前',
      connection:networkAgeMs>1400?'房主断开':p.online?'在线':'未入座',
      videoReady,
      video:!p.online?'等待画面':networkAgeMs>1400?'画面中断':p.hp<=0?'复活中':p.heatLocked?'等待冷却':frameAgeMs>600?'画面待更新':'仿真画面'
    };
  }
  const api={MapPeek,MapCamera,peerState};
  window.WhugaSeatMap=api;
  if(!window.document)return;
  const el=id=>document.getElementById(id), map=el('large-map'), mini=el('mini');
  const peers=el('map-peers'),container=map.parentElement;
  const names={1:'重装',3:'步兵',4:'步兵',7:'哨兵'},side=['红','蓝'];
  const setText=(node,value)=>{if(node.textContent!==value)node.textContent=value;};
  const setStyle=(node,name,value)=>{if(node.style[name]!==value)node.style[name]=value;};
  const setAttribute=(node,name,value)=>{if(node.getAttribute(name)!==value)node.setAttribute(name,value);};
  const tiles=new Map(),zooms=new Map(),camera=new MapCamera(),peek=new MapPeek();
  let args=null,key='',selected=null,onSelect=()=>{},interact=()=>{},drag=null,suppressClick=false;
  const nearButton=document.createElement('button'),returnButton=document.createElement('button');
  nearButton.type=returnButton.type='button';nearButton.id='map-near';returnButton.id='map-return';
  nearButton.textContent='看近景';returnButton.textContent='返回原视角';
  const viewTools=document.createElement('div');viewTools.className='map-view-tools';
  viewTools.append(nearButton,returnButton);container.querySelector('.sheet-title').append(viewTools);
  const settings=document.createElement('label');settings.className='hold-map-option';
  const hold=document.createElement('input');hold.type='checkbox';hold.id='hold-map';
  try{hold.checked=localStorage.getItem('whugamaster.holdMap.v1')==='true';}catch(_){}
  settings.append(hold,document.createTextNode(' 长按 M 松手收图（轻点仍为开关）'));
  el('key-settings').append(settings);
  hold.addEventListener('change',()=>{peek.cancel();try{localStorage.setItem('whugamaster.holdMap.v1',String(hold.checked));}catch(_){}});
  function reset(){
    for(const pair of tiles.values()){pair.small.remove();pair.map.remove();}
    tiles.clear();zooms.clear();camera.reset();peek.cancel();key='';args=null;selected=null;drag=null;
  }
  function point(p){const q=window.fieldPings.project(p,args.state.world,args.player.team);return camera.output(q.u,q.v);}
  function title(p){return names[p.role]?side[p.team]+' '+names[p.role]+' '+p.role:side[p.team]+'方 · 岗位待选';}
  function select(slot,expand,mapTile){
    interact();onSelect(slot,expand,mapTile);
  }
  function makeTile(slot,onMap){
    const node=document.createElement('button');node.type='button';node.className=onMap?'map-peer':'peer-tile';
    node.dataset.seatSlot=slot;
    const label=document.createElement('span');label.className='tile-label';label.append(document.createElement('span'),document.createElement('small'));
    const body=document.createElement('span');body.className='peer-screen';
    const canvas=document.createElement('canvas');canvas.dataset.peerSlot=slot;
    const wait=document.createElement('span');wait.className='peer-placeholder';body.append(canvas,wait);
    const status=document.createElement('span');status.className='peer-state';
    const detail=document.createElement('span');detail.className='peer-zoom';
    body.append(detail);node.append(label,body,status);
    node.seatParts={title:label.firstChild,online:label.lastChild,canvas,wait,status,detail};
    node.onclick=()=>select(slot,true,onMap);
    node.addEventListener('wheel',event=>{
      event.preventDefault();event.stopPropagation();interact();
      zooms.set(slot,clamp((zooms.get(slot)||1)+(event.deltaY<0?.25:-.25),1,4));
      for(const box of [tiles.get(slot)?.small,tiles.get(slot)?.map])if(box)applyZoom(box,slot);
    },{passive:false});
    (onMap?container:peers).append(node);return node;
  }
  function applyZoom(node,slot){
    const zoom=zooms.get(slot)||1;
    setStyle(node.seatParts.canvas,'transform','scale('+zoom+')');
    setText(node.seatParts.detail,zoom>1?zoom.toFixed(2)+'×':'');
  }
  function update(next){
    args=next;const {state:s,player:p,others,view,peerLarge,peerVisible,selectedPeer,now,networkAgeMs=0}=next;
    const nextKey=[s.mode,s.round,s.me].join(':');
    if(key!==nextKey){reset();args=next;key=nextKey;}
    selected=selectedPeer;
    if(networkAgeMs>1400)peek.cancel();
    const valid=new Set(others.map(q=>q.slot));
    for(const [slot,pair] of tiles)if(!valid.has(slot)){pair.small.remove();pair.map.remove();tiles.delete(slot);zooms.delete(slot);}
    peers.hidden=!peerVisible||!!view;
    setText(el('map-title'),'场馆 · '+side[p.team]+'方　[M]');
    setText(el('large-map-title'),(s.mode==='league'?'2027 高校联盟赛':'2027 超级对抗赛')+' · '+side[p.team]+'方');
    const rect=view==='map'?window.fieldPings.mapRect(map):null;
    const occupied=[];
    const pins=rect?s.players.filter(q=>peerState(q,networkAgeMs).hasPosition).map(q=>{
      const uv=point(q);return {x:rect.left+uv.u*rect.width,y:rect.top+uv.v*rect.height};
    }):[];
    others.forEach((q,index)=>{
      let pair=tiles.get(q.slot);if(!pair){pair={small:makeTile(q.slot,false),map:makeTile(q.slot,true)};tiles.set(q.slot,pair);}
      const pst=peerState(q,networkAgeMs,now-Number(pair.map.seatParts.canvas.dataset.lastFrameAt||-Infinity));
      for(const node of [pair.small,pair.map]){
        const {canvas,wait,title:caption,online,status}=node.seatParts;
        const frameAge=now-Number(canvas.dataset.lastFrameAt||-Infinity),st=peerState(q,networkAgeMs,frameAge);
        setText(caption,title(q));
        setText(online,st.connection);const onlineClass=q.online&&networkAgeMs<=1400?'online':'';
        if(online.className!==onlineClass)online.className=onlineClass;
        setText(status,st.position+' · '+st.video);
        if(canvas.hidden===st.videoReady)canvas.hidden=!st.videoReady;
        const waitHidden=st.videoReady&&frameAge<=600;if(wait.hidden!==waitHidden)wait.hidden=waitHidden;
        setText(wait,st.video);
        node.classList.toggle('selected',q.slot===selected);setAttribute(node,'aria-pressed',String(q.slot===selected));
        setAttribute(node,'title',title(q)+' · '+st.position+' · '+st.video+'；点击放大，滚轮缩放');
        applyZoom(node,q.slot);
      }
      setStyle(pair.small,'order',String(index));pair.small.classList.toggle('large',!!peerLarge&&q.slot===(selected??others[0]?.slot));
      pair.map.hidden=view!=='map';pair.map.classList.toggle('expanded',next.expandedMapSlot===q.slot);
      if(!rect?.width)return;
      const pos=point(q),inside=pst.hasPosition&&pos.u>=0&&pos.u<=1&&pos.v>=0&&pos.v<=1;
      // Card dimensions only change with viewport/expansion, not each game tick.
      // Avoid a forced layout after every unchanged status text or transform.
      const measureKey=[innerWidth,innerHeight,next.expandedMapSlot===q.slot].join(':');
      if(pair.measureKey!==measureKey){pair.size={w:pair.map.offsetWidth,h:pair.map.offsetHeight};pair.measureKey=measureKey;}
      const {w:bw,h:bh}=pair.size;
      // A hovered tile stays still while its video continues rendering.
      if(!pair.map.matches(':hover')||!pair.map.style.left){
        const x=rect.left+pos.u*rect.width,y=rect.top+pos.v*rect.height;
        const candidates=inside?[[x+32,y+6],[x-bw-32,y-bh-6],[x+32,y-bh-6],[x-bw-32,y+6],
          [x+32,y+bh+12],[x-bw-32,y-2*bh-12]]:[];
        for(const row of [1,0,.5])for(let i=0;i<Math.max(3,others.length);i++)candidates.push([rect.left+8+i*(bw+6),rect.top+(rect.height-bh)*row-6]);
        let placed=null;
        for(const [tx,ty] of candidates){
          const box={x:clamp(tx,rect.left,rect.left+Math.max(0,rect.width-bw)),y:clamp(ty,rect.top,rect.top+Math.max(0,rect.height-bh)),w:bw,h:bh};
          placed=box;
          const missesCards=occupied.every(r=>box.x+box.w+5<=r.x||box.x>=r.x+r.w+5||box.y+box.h+5<=r.y||box.y>=r.y+r.h+5);
          const missesPieces=pins.every(pin=>pin.x<box.x-90||pin.x>box.x+box.w+90||pin.y<box.y-35||pin.y>box.y+box.h+35);
          if(missesCards&&missesPieces)break;
        }
        setStyle(pair.map,'left',Math.round(placed.x)+'px');setStyle(pair.map,'top',Math.round(placed.y)+'px');
      }
      occupied.push({x:parseFloat(pair.map.style.left),y:parseFloat(pair.map.style.top),w:bw,h:bh});
      setStyle(pair.map,'zIndex',next.expandedMapSlot===q.slot?'3':'1');
    });
    nearButton.disabled=!others.some(q=>q.slot===selected&&peerState(q,networkAgeMs).hasPosition);
    returnButton.disabled=camera.zoom===1&&!camera.saved;
  }
  nearButton.onclick=()=>{
    const p=args?.others.find(q=>q.slot===selected);if(!p)return;
    interact();const uv=window.fieldPings.project(p,args.state.world,args.player.team);camera.near(uv.u,uv.v);
  };
  returnButton.onclick=()=>{interact();camera.restore();};
  function coords(event){const rect=window.fieldPings.mapRect(map);return {u:(event.clientX-rect.left)/rect.width,v:(event.clientY-rect.top)/rect.height,rect};}
  function hit(event,canvas=map){
    if(!args||window.fieldPings.isArmed?.())return null;
    const rect=window.fieldPings.mapRect(canvas),u=(event.clientX-rect.left)/rect.width,v=(event.clientY-rect.top)/rect.height;
    let best=null,distance=24;
    for(const p of args.others){
      if(!peerState(p,args.networkAgeMs||0).hasPosition)continue;
      const uv=canvas===map?point(p):window.fieldPings.project(p,args.state.world,args.player.team);
      const d=Math.hypot((uv.u-u)*rect.width,(uv.v-v)*rect.height);
      if(d<distance){distance=d;best=p;}
    }
    return best;
  }
  map.addEventListener('click',event=>{
    if(suppressClick){suppressClick=false;return;}
    const p=hit(event);if(!p)return;event.preventDefault();event.stopPropagation();
    if(selected===p.slot)nearButton.click();else select(p.slot,false,true);
  });
  mini.addEventListener('click',event=>{
    const p=hit(event,mini);if(!p)return;event.preventDefault();event.stopPropagation();select(p.slot,false,false);
  });
  map.addEventListener('wheel',event=>{if(!args)return;event.preventDefault();interact();const p=coords(event);camera.wheel(p.u,p.v,event.deltaY);},{passive:false});
  map.addEventListener('pointerdown',event=>{
    interact();if(event.button!==0||window.fieldPings.isArmed?.())return;
    drag={x:event.clientX,y:event.clientY,u:camera.u,v:camera.v,moved:false};map.setPointerCapture?.(event.pointerId);
  });
  map.addEventListener('pointermove',event=>{
    if(!drag)return;const rect=window.fieldPings.mapRect(map),dx=event.clientX-drag.x,dy=event.clientY-drag.y;
    if(Math.hypot(dx,dy)>5)drag.moved=true;
    if(drag.moved){camera.u=drag.u-dx/rect.width/camera.zoom;camera.v=drag.v-dy/rect.height/camera.zoom;camera.limits();}
  });
  map.addEventListener('pointerup',()=>{suppressClick=!!drag?.moved;drag=null;});
  map.addEventListener('pointercancel',()=>{drag=null;});
  container.addEventListener('pointerdown',()=>{interact();},{capture:true});
  container.addEventListener('wheel',()=>{interact();},{capture:true,passive:true});
  window.whugaSeats={reset,update,peek,camera,
    bind(selectCallback,interactionCallback){onSelect=selectCallback;interact=()=>{peek.cancel();interactionCallback?.();};},
    holdEnabled:()=>hold.checked,
    applyMapTransform(ctx,W,H){ctx.translate(W/2,H/2);ctx.scale(camera.zoom,camera.zoom);ctx.translate(-camera.u*W,-camera.v*H);},
    mapOutput:(u,v)=>camera.output(u,v),
    mapInput(clientX,clientY,rect){const uv=camera.input((clientX-rect.left)/rect.width,(clientY-rect.top)/rect.height);return {clientX:rect.left+uv.u*rect.width,clientY:rect.top+uv.v*rect.height};},
    pointState:(p,age)=>peerState(p,age),
    zoom:slot=>zooms.get(slot)||1,
    get selected(){return selected;}
  };
})();
