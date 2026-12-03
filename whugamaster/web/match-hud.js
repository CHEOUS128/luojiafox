'use strict';
(() => {
  const el = id => document.getElementById(id);
  const names = {1:'重装 1',3:'步兵 3',4:'步兵 4',7:'哨兵 7'};
  const sideName = ['红方','蓝方'];
  const roles = [1,3,4,7];
  const logs = [];
  const orderSize=el('ammo-packs'), presets=Array.from(el('ammo-presets').querySelectorAll('button'));
  let previous = null;
  let secondaryAvailable = false;
  const smallTiles=el('map-peers'), mapContainer=el('large-map').parentElement;
  let expandedMapSlot=null, displayed='', headerMode='';
  const peerTiles=new Map();
  function resetPeers(){
    for(const pair of peerTiles.values()){pair.small.remove();pair.map.remove();}
    peerTiles.clear();expandedMapSlot=null;displayed='';
  }
  function makeTile(slot,map){
    const box=document.createElement('button');
    box.className=map?'map-peer':'peer-tile';box.type='button';
    const label=document.createElement('span');label.className='tile-label';
    const title=document.createElement('span'),status=document.createElement('small');
    label.append(title,status);
    const screen=document.createElement('canvas');screen.dataset.peerSlot=slot;
    const wait=document.createElement('span');wait.className='peer-placeholder';
    box.append(label,screen,wait);
    box.onclick=()=>{if(map)expandedMapSlot=expandedMapSlot===slot?null:slot;else window.chooseMate(slot);};
    (map?mapContainer:smallTiles).append(box);
    return box;
  }
  function text(id,value) {
    const node = el(id);
    if (node && node.textContent !== value) node.textContent = value;
  }
  // Keep row order, spacing and labels in sync with DrawCupTeam and DrawCupHeader.
  function teamHeader(team,mode) {
    const side=team===0?'red':'blue',season=mode==='league'||mode==='outpost';
    const activeRoles=mode==='league'?[1,3,7]:roles;
    const bars=mode==='outpost'?
      '<div class="health-meter season-meter"><i id="'+side+'-base-fill"></i><span>'+sideName[team]+'基地 <small id="'+side+'-base-state"></small></span><strong id="'+side+'-base-hp">等待</strong></div>'+
      '<div class="station-line"><div class="health-meter season-meter"><i id="'+side+'-outpost-fill"></i><span>'+(team?'B':'R')+' 前哨 <small id="'+side+'-outpost-state"></small></span><strong id="'+side+'-outpost-hp">等待</strong></div><span class="control">累计控制度　<b id="'+side+'-control">0</b></span></div>':season?
      '<div class="health-meter season-meter"><i id="'+side+'-control-fill"></i><span>'+sideName[team]+(mode==='league'?'控制度':'累计控制度')+'</span><strong id="'+side+'-control">等待</strong></div>':
      '<div class="health-meter"><span>'+sideName[team]+'基地</span><span>等待</span></div><div class="station-line"><div class="health-meter"><span>'+(team?'B':'R')+' 前哨站</span><span>等待</span></div><span class="control">累计控制度　等待</span></div>';
    el(side+'-team').innerHTML=bars+'<div class="roster" style="grid-template-columns:repeat('+activeRoles.length+',1fr)">'+activeRoles.map(role=>'<span><small>'+names[role]+'</small><span id="'+side+'-hp-'+role+'">等待</span></span>').join('')+'</div><div class="zone-status" id="'+side+'-zones"></div>';
  }
  function syncHeader(s){
    if(headerMode!==s.mode){headerMode=s.mode;teamHeader(0,s.mode);teamHeader(1,s.mode);}
    if(s.mode!=='league' && s.mode!=='outpost')return;
    for(let team=0;team<2;team++){
      const side=team?'blue':'red',league=s.mode==='league';
      text(side+'-control',s.scores[team]+(league?' / 600':' 点'));
      if(league){
        el(side+'-control-fill').style.width=Math.min(100,s.scores[team]/6)+'%';
        const held=s.zones.filter(z=>z.owner===team).map(z=>z.name);
        text(side+'-zones',held.length?'控制　'+held.join(' · '):'尚未控制阵地');
      }else{
        for(const kind of ['base','outpost']){
          const b=(s.structures||[]).find(v=>v.home===team && v.kind===kind);
          const prefix=side+'-'+kind;
          text(prefix+'-hp',b?b.hp+' / '+b.maxHp:'等待');
          text(prefix+'-state',!b?'':!b.alive?'已毁':kind==='base'?
            (b.armorOpen?'已开甲':b.armorOpening?'展开中':'护甲闭合')+' · '+(b.protected?'防御保护':'防御解除'):sideName[b.team]+'持有');
          const fill=el(prefix+'-fill');
          fill.style.width=(b&&b.maxHp>0?Math.max(0,Math.min(100,100*b.hp/b.maxHp)):0)+'%';
          fill.style.backgroundColor=b?(b.team?'#159dc9':'#c94044'):'';
        }
        const held=s.zones.filter(z=>z.owner===team).map(z=>z.name+(z.contested?'（争夺）':z.full?'（完全）':'（临时）'));
        text(side+'-zones',held.length?held.join('　'):'当前未控制阵地');
      }
    }
  }
  const seatRole=p=>roles.includes(p.role)?p.role:0;
  const jumps=role=>role===1 || role===3;
  const stanceText={standing:'站立',low:'低姿',air:'腾空'};
  const keyLabel=action=>window.whugaKeys.label(action);
  const moveHelp=role=>jumps(role)?'按 '+keyLabel('jump')+' 跳跃，落地后可以再跳。':'按 '+keyLabel('crouch')+' 降低姿态，穿过后再按一次起身。';
  const selector=el('role-select');
  function explainSelection() {
    const role=Number(selector.value);
    text('role-help',role?names[role]+' 号　'+moveHelp(role):'重装 1、步兵 3 按 '+keyLabel('jump')+' 跳跃；步兵 4、哨兵 7 按 '+keyLabel('crouch')+' 切换低姿。');
  }
  selector.addEventListener('change',explainSelection);
  window.addEventListener('whuga-keybindings-change',explainSelection);
  explainSelection();
  const phaseLabel = {waiting:'等待入场',playing:'比赛中',ended:'比赛结算'};
  function mmss(seconds) {
    const left = Math.max(0, Math.ceil(seconds));
    return String(Math.floor(left/60)).padStart(2,'0')+':'+String(left%60).padStart(2,'0');
  }
  function setRoster(s,stale) {
    for (let team=0;team<2;team++) {
      for (const role of roles) {
        const p=s.players.find(p=>p.online && p.team===team && seatRole(p)===role);
        const id=(team?'blue':'red')+'-hp-'+role;
        text(id,p && !stale ? p.hp+' / '+(p.maxHp||100) : '待入座');
        if(el(id))el(id).classList.toggle('zero',!!p && !stale && p.hp===0);
      }
    }
  }
  function peers(args){
    const {state:s,player:p,others,view,offline,peerVisible,peerLarge,selectedPeer}=args;
    const code=[s.mode,s.round,s.me,others.map(q=>q.slot).join('/')].join(':');
    if(displayed!==code){resetPeers();displayed=code;}
    text('map-title','场馆 · '+sideName[p.team]+'　[M]');
    text('large-map-title',(s.mode==='league'?'2027 高校联盟赛':'2027 超级对抗赛')+' · '+sideName[p.team]);
    smallTiles.hidden=!peerVisible || !!view;
    const rect=view==='map'?window.fieldPings.mapRect(el('large-map')):null;
    for(const [index,q] of others.entries()){
      let pair=peerTiles.get(q.slot);
      if(!pair){pair={small:makeTile(q.slot,false),map:makeTile(q.slot,true)};peerTiles.set(q.slot,pair);}
      const active=q.online && !offline && q.hp>0 && !q.heatLocked;
      const status=!q.online?'待入座':offline?'掉线':q.hp===0?'复活中':q.heatLocked?'超热':'在线';
      const labelKey=q.role+'|'+status;
      if(labelKey!==pair.labelKey)for(const node of [pair.small,pair.map]){
        const [label,screen,wait]=node.children;
        label.firstChild.textContent=(names[q.role]||'队友')+(q.role?' 号':'');
        label.lastChild.textContent=status;label.lastChild.className=active?'online':'';
        screen.hidden=!active;wait.hidden=active;wait.textContent=status==='超热'?'等待冷却':'等待队友视角';
      }
      pair.labelKey=labelKey;
      pair.small.style.order=index;
      pair.small.classList.toggle('large',!!peerLarge && q.slot===(selectedPeer??others[0].slot));
      pair.map.hidden=view!=='map';pair.map.classList.toggle('expanded',expandedMapSlot===q.slot);
      if(!rect?.width)continue;
      const {left,top,width:w,height:h}=rect;
      const uv=window.fieldPings.project(q,s.world,p.team);
      const x=left+uv.u*w,y=top+uv.v*h;
      const bw=pair.map.offsetWidth,bh=pair.map.offsetHeight;
      if(!pair.map.matches(':hover') || !pair.map.style.left) {
        const tx=q.online?(index%2===1?x-bw-16:x+16):left+bw*index;
        const ty=q.online?(index%2===1?y-bh-6:y+6):top+h-bh;
        pair.map.style.left=Math.round(Math.max(left,Math.min(tx,left+w-bw)))+'px';
        pair.map.style.top=Math.round(Math.max(top,Math.min(ty,top+h-bh)))+'px';
      }
      pair.map.style.zIndex=expandedMapSlot===q.slot?'3':'1';
    }
  }
  function updateLog(s,p,other,offline) {
    const current={round:s.round,mode:s.mode,me:s.me,phase:s.phase,hp:p.hp,other:other.online,offline,stance:p.stance,blocked:!!p.blockedStand};
    const lines=[];
    if(!previous || previous.me!==s.me || previous.mode!==s.mode || previous.round!==s.round || (s.phase==='waiting' && previous.phase!=='waiting')) {
      logs.length=0;lines.push((names[seatRole(p)]||'本席')+' 已进入房间');
    }
    if(!previous || previous.phase!==s.phase || previous.round!==s.round) lines.push(phaseLabel[s.phase]||'等待赛况');
    if(previous && previous.round===s.round && previous.hp>p.hp)lines.push('本车掉血　'+previous.hp+' → '+p.hp);
    if(previous && previous.hp===0 && p.hp>0 && s.phase==='playing')lines.push('本车已回场');
    if(previous && previous.other!==other.online)lines.push(other.online?'另一席已加入':'另一席已离开');
    if(previous && previous.offline!==offline)lines.push(offline?'房间连接中断':'房间连接恢复');
    if(previous && previous.round===s.round && s.phase==='playing' && !offline && p.respawn<=0) {
      if(current.blocked && !previous.blocked)lines.push('头顶空间不足，保持低姿');
      if(previous.stance!==p.stance && stanceText[p.stance])lines.push('本车姿态　'+stanceText[p.stance]);
    }
    previous=current;
    if(!lines.length)return;
    for(const line of lines) logs.unshift('['+mmss(s.remaining)+'] '+line);
    logs.length=Math.min(5,logs.length);
    const list=el('log-lines');list.replaceChildren();
    for(const line of logs){const li=document.createElement('li');li.textContent=line;list.appendChild(li);}
  }
  const heatName = profile => profile==='burst'?'爆发优先':'冷却优先';
  function showSeatMenu(role,season,p) {
    const box=el('menu-role');
    const key=[role,season,p.heatProfile,p.chassisProfile].join(':');
    if(box.dataset.role===key)return;
    box.dataset.role=key;
    if(p.heatProfile){
      const chassis=p.chassisProfile ? (p.chassisProfile==='power'?'功率优先':'血量优先')+'底盘' : '';
      box.textContent=[chassis,heatName(p.heatProfile),'本局已锁定'].filter(Boolean).join(' · ');
      el('seat-extra').textContent=chassis;
      return;
    }
    if(season){
      const caption=role===1?'重装 · 已完成装配':role===7?'哨兵 · 手动操作':'步兵 · 默认配置';
      box.textContent=caption;el('seat-extra').textContent=caption;
      return;
    }
    if(role===1)box.innerHTML='<h4>科技核心 · 能量单元装配</h4><div class="menu-muted">核心位置、最高难度　等待裁判数据</div><button disabled>申请装配</button>';
    else box.replaceChildren();
    el('seat-extra').innerHTML=role===1?'<div>己方科技等级　等待</div><div>最近装配通报　等待</div>':role===3||role===4?'<div>本车底盘　等待</div>':'';
  }
  function update(args) {
    const {state:s,player:p,other,view,offline,peerVisible,peerLarge,info,hint,flash,narrowMain}=args;
    const season=s.mode==='league'||s.mode==='outpost', coop=s.mode==='coop',role=seatRole(p),stage=offline?'赛况待更新':phaseLabel[s.phase];
    const identity=sideName[p.team]+(names[role]||'身份待确认'),score='第 '+(s.round||1)+' 局 · '+(coop?'占点 '+s.scores[0]+' / '+s.goal:'比分 '+s.scores[0]+' : '+s.scores[1]);
    text('clock',mmss(s.remaining));text('stage',stage);text('round-score',score);text('identity',s.seats+' 人房 · '+identity);syncHeader(s);
    setRoster(s,offline);updateLog(s,p,other,offline);showSeatMenu(role,season,p);
    if(season){
      text('vehicle-buff',offline?'等待状态':p.weak?(p.invincible?'虚弱 · 复活保护':'虚弱 · 返回补给区'):p.invincible?'复活保护中':'正常');
    }else {text('vehicle-buff','等待增益数据');}
    text('vehicle-level',p.level?(season?'步兵满级 · '+p.level+' 级':'步兵热量 · '+p.level+' 级试玩'):s.mode==='outpost' && role===1?'重装 · 等级 1':'');
    el('xp-wait').hidden=true;
    text('hp',offline?'等待':p.hp+' / '+(p.maxHp||100));
    el('hp-bar').style.width=(offline?0:Math.max(0,Math.min(100,p.hp/(p.maxHp||100)*100)))+'%';
    text('menu-seat',identity+' 号　/　'+stage);
    const blocked=!offline && s.phase==='playing' && p.respawn<=0 && p.blockedStand;
    const posture=offline?'等待':stanceText[p.stance]||'等待';
    text('stance-row','姿态　'+(p.respawn>0?'等待回场':posture)+(blocked?' · 头顶空间不足':'')+(p.spinning && !offline?' · 小陀螺已开':''));
    el('stance-row').classList.toggle('blocked',!!blocked);
    text('move-help',role?'本车姿态　'+posture+'　　'+moveHelp(role)+'　Q 开关原地小陀螺':'等待房间确认岗位');
    text('terrain-help',season ? moveHelp(role) : !role?'等待入座':jumps(role)?'按 M 找「跳跃」练习点。走到台阶前，向前移动时按 '+keyLabel('jump')+'；左下会显示「腾空」。':'按 M 找「通洞」练习点。在入口按 '+keyLabel('crouch')+'，左下显示「低姿」。出洞后再按一次起身。');
    text('room-recap','房间地址　'+((info && info.addresses && info.addresses[0]) || location.origin));
    text('connection-status','房间赛况　'+(offline?'等待恢复':'已连接')+'　　本车画面　'+(narrowMain?'窄视野':'全幅'));
    el('menu-layer').hidden=view!=='menu';el('map-layer').hidden=view!=='map';el('finish-layer').hidden=s.phase!=='ended';
    el('coop-help').hidden=!args.others.length;
    el('reticle').hidden=!!view || !!p.heatLocked || peerLarge || s.phase!=='playing' || p.respawn>0;
    el('damage').style.opacity=flash?'.86':'0';
    text('second-label',narrowMain?'仿真全幅':'仿真窄视野');
    el('secondary-canvas').hidden=!secondaryAvailable || offline || p.heatLocked;
    el('secondary-wait').hidden=secondaryAvailable && !offline && !p.heatLocked;
    peers(args);
    const heatReady=!offline && Number.isFinite(p.heat) && p.heatLimit>0;
    const heatLabel=p.heatProfile?heatName(p.heatProfile)+'　热量':'枪口热量';
    text('heat-caption',heatLabel+'　'+(offline?'等待':heatReady?Math.ceil(p.heat)+' / '+p.heatLimit+'　每秒冷却 '+p.cooling+(p.fireWaitReason==='heat'?' · 冷却等待':''):'等待热量数据'));
    el('heat-fill').parentElement.hidden=!p.heatLimit;
    const ratio=heatReady?p.heat/p.heatLimit:0;
    el('heat-fill').style.width=Math.min(100,ratio*100)+'%';el('heat-fill').style.background=p.heatLocked?'#ff635d':window.WhugaReticleHud.heatColor(ratio);
    el('view-loss').hidden=!p.heatLocked || s.phase!=='playing';
    text('ammo','允许发弹量　'+(!season?'试玩不限弹量':offline?'等待':p.ammo));
    text('menu-title',(s.mode==='league'?'高校联盟赛':s.mode==='outpost'?'超级对抗赛 · 阵地争夺':'双人试玩')+'　/　岗位菜单');
    el('shop').hidden=!season;
    if(season && view==='menu'){
      const preallocated=s.mode==='league' && p.role===7;
      const perPack=p.role===1?1:10, maxRounds=p.maxAmmoPacks*perPack;
      text('funds','本队 '+s.coins[p.team]+' 金币 · '+(preallocated?'哨兵使用开局配给':p.atSupply?'本次最多可换 '+maxRounds+' 发':'到己方补给区兑换弹量'));
      el('ammo-order').hidden=preallocated;
      if(orderSize.dataset.unit!==String(perPack)){
        orderSize.min=orderSize.step=orderSize.dataset.unit=String(perPack);
        orderSize.value=String(perPack);
      }
      orderSize.max=String(maxRounds);
      const rounds=orderSize.valueAsNumber, packs=rounds/perPack;
      const canOrder=!preallocated && !offline && s.phase==='playing' && p.atSupply && p.hp>0 && !args.shopBusy;
      orderSize.disabled=!canOrder;
      for(const button of presets){
        const amount=Number(button.dataset.packs)*perPack;
        const caption=amount+' 发';
        if(button.textContent!==caption)button.textContent=caption;
        button.setAttribute('aria-pressed',String(rounds===amount));
        button.disabled=!canOrder || amount>maxRounds;
      }
      const valid=Number.isSafeInteger(packs) && packs>0 && packs<=p.maxAmmoPacks;
      const quantityHint=maxRounds<=0?'暂无可兑弹量':rounds>maxRounds?'最多可换 '+maxRounds+' 发':perPack===1?'请输入正整数':'请输入 10 的倍数';
      text('buy-ammo',valid?'花 '+(packs*10)+' 金币换 '+rounds+' 发':quantityHint);
      el('buy-ammo').disabled=!canOrder || !valid;
      el('buy-revive').hidden=s.mode!=='outpost' || p.hp>0;
      text('buy-revive','立即复活 · '+p.buybackCost+' 金币');
      el('buy-revive').disabled=args.shopBusy || offline || s.phase!=='playing' || p.hp>0 || s.coins[p.team]<p.buybackCost;
    }
    const address=info && info.addresses && info.addresses[0];
    text('notice',offline?'房间连接中断 · 正在重连':s.phase==='waiting'?'等待玩家 · '+s.players.filter(q=>q.online).length+' / '+s.seats+(address?'\n'+address:''):p.spaceBlocked?'回场位置被占 · 等待空位':p.respawn>0?'退场 · '+Math.ceil(p.respawn)+' 秒后回场':p.spinning && hint?hint:p.heatLocked?'过热 · 第一视角和光球暂停':blocked?'头顶空间不足 · 走到空地后再按 '+keyLabel('crouch')+' 起身':p.weak?'虚弱 · 请回己方补给区':hint||'');
    const inside=q=>q.online && q.respawn<=0 && Math.hypot(q.x-s.center.x,q.z-s.center.z)<=s.center.r;
    let objective;
    if(season){
      const here=s.zones[s.mode==='league'?p.leaguePad:p.cupPad];
      objective=here?here.name+' · '+(here.contested?'双方争夺':here.owner===p.team?s.mode==='outpost'?(here.full?'己方完全控制':'己方临时控制'):'己方控制':'占领进度 '+Number(here.progress[p.team]).toFixed(1)+' / 5'):(p.atSupply?'己方补给区 · Esc 兑换弹量':'M 查看阵地与补给区');
      const cup=s.cupObjective;
      if(s.mode==='outpost'&&cup){
        if(cup.pointZone>=0&&here)objective=(here.home===0?'R ':'B ')+cup.pointName+' · '+(here.contested?'双方争夺':here.owner===p.team?(here.full?'己方完全控制':'己方临时控制'):'占领进度 '+Number(here.progress[p.team]).toFixed(1)+' / 5');
        else if(cup.pointZone===2+p.team&&cup.pointName==='堡垒')objective='己方堡垒 · 己方前哨失控后生效';
        if(cup.atEnemyFortress||cup.status==='paused'){
          const title='敌方堡垒 · ';
          const progress=(Math.floor(Number(cup.progressSeconds)*10+1e-6)/10).toFixed(1);
          const states={open:'基地已开甲',opening:'基地护甲展开中',unavailable:'需存活且解除虚弱',need_enemy_outpost:'需先控制敌方前哨阵地',go_to_enemy_fortress:'进入堡垒启动10秒开甲'};
          objective=title+(cup.status==='activating'?'开甲计时 '+progress+' / 10 秒':
            cup.status==='before_three_minutes'?'开赛满3分钟解锁 · 还需 '+Math.ceil(cup.unlockSeconds)+' 秒':
            cup.status==='paused'?'开甲暂停 '+progress+' / 10 秒 · '+Number(cup.holdSeconds).toFixed(1)+'秒内返回':states[cup.status]||'');
        }
      }
    } else objective=inside(p)?(inside(other)&&other.team!==p.team?'中央区 · 双方争夺中':'中央区 · 正在占领'):'进入中央圈占点';
    text('objective',!offline&&s.phase==='playing'&&p.respawn<=0?objective:'');
    if(s.phase==='ended') {
      text('result',s.result||'本局结束');
      text('result-score',coop?'合作积分 '+s.scores[0]+' / '+s.goal:'红方 '+s.scores[0]+'　—　蓝方 '+s.scores[1]);
    }
  }
  window.matchHud = {update,setSecondaryAvailable(available){secondaryAvailable=!!available;},reset(){previous=null;logs.length=0;resetPeers();}};
})();
