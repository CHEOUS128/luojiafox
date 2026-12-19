'use strict';
(() => {
  function cupCapture(zone,structures,kind){
    // CupZoneView sends complementary control shares. The structure's current
    // team is FullOwner, so only the opposite side's charge is an attack timer.
    const b=(structures||[]).find(v=>v.kind===kind&&v.home===zone.home);
    if(!b||(b.team!==0&&b.team!==1))return null;
    const team=1-b.team,seconds=zone.progress?.[team];
    return Number.isFinite(seconds)&&seconds>0&&seconds<5?{team,seconds}:null;
  }
  // Pure display state: only room snapshots enter here. It is never fed to aim/control.
  // Match seconds (not wall-clock render frames) define the 10-second comparison.
  function createMetrics() {
    let key='',last=null,history=[],second=null,packetAt=null;
    const changes=new Map();
    const reset=()=>{key='';last=null;history=[];second=null;packetAt=null;changes.clear();};
    function observeChange(id,value,increasing,now,playing) {
      if(!Number.isFinite(value)){changes.delete(id);return;}
      let q=changes.get(id);
      if(!q || !playing || now<q.received || now-q.received>=4000)q={value,before:value,changed:null,received:now};
      else if(increasing?value>q.value:value<q.value){
        q.before=strength(q,now)>0?(increasing?Math.min(q.before,q.value):Math.max(q.before,q.value)):q.value;
        q.changed=now;
      }else if(value!==q.value){q.before=value;q.changed=null;}
      q.value=value;q.received=now;changes.set(id,q);
    }
    function strength(q,now){return q&&q.changed!==null?Math.max(0,Math.min(1,1-(now-q.changed)/520)):0;}
    return {reset,changes,strength,
      observe(s,p,offline,now){
        const nextKey=[s.mode,s.round,s.me].join(':');
        const newSession=nextKey!==key;
        if(newSession){reset();key=nextKey;}
        const events=[],playing=s.phase==='playing'&&!offline;
        if(offline){last=null;history=[];second=null;packetAt=null;changes.clear();return {events,newSession,trend:[null,null]};}
        const scores=s.scores||[],valid=scores.length===2&&scores.every(Number.isFinite);
        if(!playing||!valid){history=[];second=null;packetAt=null;}
        else {
          const t=Math.floor(s.remaining);
          if(!Number.isFinite(t)||t<0){history=[];second=null;}
          else {
            if(second!==null&&((t!==second&&second-t!==1)||(packetAt!==null&&now-packetAt>=4000)))history=[];
            if(t!==second||!history.length){history.push(scores.slice());if(history.length>11)history.shift();}
            else if(!s.paused)history[history.length-1]=scores.slice();
            second=t;packetAt=now;
          }
        }
        scores.forEach((v,i)=>observeChange('control-'+i,v,false,now,playing));
        scores.forEach((v,i)=>observeChange('points-'+i,v,true,now,playing));
        for(const b of s.structures||[])if(b.kind==='base')observeChange('base-'+b.home,b.hp,false,now,playing);
        observeChange('own-hp',p.hp,false,now,playing&&(!last||last.lifeId===p.lifeId));
        if(last){
          if(last.phase!==s.phase)events.push(s.phase==='playing'?'比赛开始':s.phase==='ended'?'本局结束 · '+(s.result||'查看结算'):'等待玩家入场');
          if(playing&&last.phase==='playing'){
            if(p.hp<last.hp&&p.lifeId===last.lifeId)events.push('本车掉血　'+last.hp+' → '+p.hp);
            if(last.hp===0&&p.hp>0)events.push('本车已回场');
            for(const [i,z] of (s.zones||[]).entries()){
              const old=last.zones[i];
              if(old&&(old.owner!==z.owner||old.full!==z.full))events.push(z.name+' · '+(z.owner<0?'未控制':(z.owner?'蓝方':'红方')+(s.mode==='outpost'?(z.full?'完全控制':'临时控制'):'控制')));
            }
            for(const b of s.structures||[]){
              const old=last.structures.find(v=>v.kind===b.kind&&v.home===b.home);
              if(!old)continue;
              const title=(b.home?'B ':'R ')+(b.kind==='base'?'基地':'前哨站');
              if(old.alive&&!b.alive)events.push(title+'已被摧毁');
              else if(b.kind==='base'&&!old.armorOpen&&b.armorOpen)events.push(title+'护甲已展开');
              else if(old.team!==b.team)events.push(title+' · '+(b.team?'蓝方':'红方')+'持有');
            }
          }
        }
        last={phase:s.phase,hp:p.hp,lifeId:p.lifeId,zones:(s.zones||[]).map(z=>({owner:z.owner,full:z.full})),structures:(s.structures||[]).map(b=>({...b}))};
        return {events,newSession,trend:history.length===11?scores.map((v,i)=>v-history[0][i]):[null,null]};
      }
    };
  }
  if(typeof module!=='undefined'&&module.exports)module.exports={createMetrics,cupCapture};
  if(typeof document==='undefined')return;
  const el = id => document.getElementById(id);
  const names = {1:'重装 1',3:'步兵 3',4:'步兵 4',7:'哨兵 7'};
  const sideName = ['红方','蓝方'];
  const roles = [1,3,4,7];
  const logs = [];
  const orderSize=el('ammo-packs'), presets=Array.from(el('ammo-presets').querySelectorAll('button'));
  let previous = null;
  let secondaryAvailable = false;
  let headerMode='',importantUntil=0;
  const metrics=createMetrics();
  const important=document.createElement('div');important.id='important-message';important.setAttribute('role','status');el('match').append(important);
  function text(id,value) {
    const node = el(id);
    if (node && node.textContent !== value) node.textContent = value;
  }
  // Keep row order, spacing and labels in sync with DrawCupTeam and DrawCupHeader.
  function teamHeader(team,mode) {
    const side=team===0?'red':'blue',season=mode==='league'||mode==='outpost';
    const activeRoles=mode==='league'?[1,3,7]:roles;
    const bars=mode==='outpost'?
      '<div class="health-meter season-meter score-ribbon"><i id="'+side+'-base-fill"></i><i class="score-trail" id="'+side+'-base-trail"></i><span>'+sideName[team]+'基地</span><strong id="'+side+'-base-hp">等待</strong></div>'+
      '<div class="station-line"><div class="health-meter season-meter"><i id="'+side+'-outpost-fill"></i><span>'+(team?'B':'R')+' 前哨站</span><strong id="'+side+'-outpost-hp">等待</strong></div><span class="control">累计控制度　<b id="'+side+'-control">等待</b></span></div><div class="building-detail"><small id="'+side+'-base-state"></small><small id="'+side+'-outpost-state"></small></div>':season?
      '<div class="health-meter season-meter score-ribbon"><i id="'+side+'-control-fill"></i><i class="score-trail" id="'+side+'-control-trail"></i><span>'+sideName[team]+'控制度</span><strong id="'+side+'-control">等待</strong><small class="control-context" id="'+side+'-context"></small></div>':
      '<div class="health-meter"><span>'+sideName[team]+'基地</span><span>等待</span></div><div class="station-line"><div class="health-meter"><span>'+(team?'B':'R')+' 前哨站</span><span>等待</span></div><span class="control">累计控制度　等待</span></div>';
    el(side+'-team').innerHTML=bars+'<div class="roster" style="grid-template-columns:repeat('+activeRoles.length+',1fr)">'+activeRoles.map(role=>'<span class="roster-seat" id="'+side+'-seat-'+role+'"><small id="'+side+'-title-'+role+'">'+names[role]+'</small>'+(mode==='league'?'<span class="roster-rail"><i id="'+side+'-hp-fill-'+role+'"></i></span>':'')+'<span id="'+side+'-hp-'+role+'">等待</span></span>').join('')+'</div><div class="zone-status" id="'+side+'-zones"></div>';
  }
  function paintTrail(prefix,id,cap,now,playing){
    const node=el(prefix+'-trail');if(!node)return;
    const q=metrics.changes.get(id),fade=playing?metrics.strength(q,now):0;
    const current=q?Math.max(0,Math.min(100,q.value/cap*100)):0;
    node.style.setProperty('--trail-start',current+'%');
    node.style.width=(q?Math.max(0,Math.min(100,q.before/cap*100)-current):0)+'%';node.style.opacity=String(fade*.79);
  }
  function syncHeader(s,p,offline,now,trend){
    if(headerMode!==s.mode){headerMode=s.mode;teamHeader(0,s.mode);teamHeader(1,s.mode);}
    el('match').dataset.hudMode=s.mode;
    if(s.mode!=='league' && s.mode!=='outpost')return;
    for(let team=0;team<2;team++){
      const side=team?'blue':'red',league=s.mode==='league';
      text(side+'-control',offline?'等待':s.scores[team]+(league?' / 600':' 点'));
      if(league){
        el(side+'-control-fill').style.width=(offline?0:Math.max(0,Math.min(100,s.scores[team]/6)))+'%';
        paintTrail(side+'-control','control-'+team,600,now,s.phase==='playing'&&!offline);
        const delta=s.scores[team]-s.scores[1-team];
        const lead=team===p.team?(delta===0?'我方持平':delta>0?'我方领先 '+delta:'我方落后 '+(-delta)):'';
        const change=s.phase==='playing'?'近10秒 '+(trend[team]===null?'等待':(trend[team]>0?'+':'')+trend[team]):'';
        text(side+'-context',offline?'等待赛况':[lead,change].filter(Boolean).join(' · '));
        const held=s.zones.filter(z=>z.owner===team).map(z=>z.name);
        text(side+'-zones',offline?'阵地状态待更新':held.length?'控制　'+held.join(' · '):'尚未控制阵地');
      }else{
        for(const kind of ['base','outpost']){
          const b=(s.structures||[]).find(v=>v.home===team && v.kind===kind);
          const prefix=side+'-'+kind;
          text(prefix+'-hp',b&&!offline?b.hp+' / '+b.maxHp:'等待');
          text(prefix+'-state',!b||offline?'':!b.alive?'已毁':kind==='base'?
            (b.armorOpen?'已开甲':b.armorOpening?'展开中':'护甲闭合')+' · '+(b.protected?'防御保护':'防御解除'):sideName[b.team]+'持有');
          const fill=el(prefix+'-fill');
          fill.style.width=(b&&b.maxHp>0&&!offline?Math.max(0,Math.min(100,100*b.hp/b.maxHp)):0)+'%';
          fill.style.backgroundColor=kind==='outpost'?'#667d8c':b?(b.team?'#159dc9':'#c94044'):'';
          if(kind==='base')paintTrail(prefix,'base-'+team,b?.maxHp||10000,now,s.phase==='playing'&&!offline);
        }
        const q=metrics.changes.get('points-'+team),fade=s.phase==='playing'&&!offline?metrics.strength(q,now):0;
        el(side+'-control').style.setProperty('--gain-strength',String(fade));
        el(side+'-control').classList.toggle('points-gain',fade>0);
        const box=el(side+'-zones'),first=team===0?0:2;
        if(box.dataset.kind!=='cup'){box.dataset.kind='cup';box.innerHTML='<span class="zone-group"></span>'+[0,1].map(i=>'<span class="zone-token"><span></span><small></small><i><b></b></i></span>').join('');}
        const group=s.zones.slice(first,first+2),pairOwner=group.length===2&&group[0].owner>=0&&group[0].owner===group[1].owner?group[0].owner:null;
        box.firstChild.textContent=(team===0?'前哨阵地':'基地阵地')+(!offline&&s.phase==='playing'&&!s.paused&&pairOwner!==null?' · '+(pairOwner?'蓝':'红')+' +'+(team===0?1:3)+'/秒':'');
        for(const [i,z] of group.entries()){
          const token=box.children[i+1],capture=cupCapture(z,s.structures,first===0?'outpost':'base');
          token.firstChild.textContent=(i?'B':'R')+' · '+(offline?'等待':z.owner<0?'未控制':sideName[z.owner]+(z.full?'完全':'临时'));
          token.dataset.owner=offline?'unknown':String(z.owner);
          token.children[1].textContent=offline?'':capture?(z.contested?'争夺 · ':'')+(capture.team?'蓝':'红')+'方占领 '+capture.seconds.toFixed(1)+' / 5秒':z.contested?'双方争夺':'';
          token.lastChild.hidden=offline||!capture;
          token.lastChild.firstChild.style.width=(capture?Math.max(0,Math.min(100,capture.seconds*20)):0)+'%';
          token.lastChild.firstChild.style.background=capture?.team?'#159dc9':'#c94044';
        }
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
        text(id,p && !stale ? p.hp+(s.mode==='league'?' / '+p.maxHp:'') : stale?'等待':'待入座');
        if(el(id))el(id).classList.toggle('zero',!!p && !stale && p.hp===0);
        const own=!!p&&p.slot===s.me;
        text((team?'blue':'red')+'-title-'+role,(own?'我 · ':'')+names[role]);
        const tile=el((team?'blue':'red')+'-seat-'+role);if(tile)tile.classList.toggle('own-seat',own);
        const fill=el((team?'blue':'red')+'-hp-fill-'+role);
        if(fill)fill.style.width=(p&&!stale&&p.maxHp>0?Math.max(0,Math.min(100,p.hp/p.maxHp*100)):0)+'%';
      }
    }
  }
  function updateLog(s,p,other,offline,events) {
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
    for(const line of events||[])if(!lines.includes(line))lines.push(line);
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
    const now=performance.now(),observation=metrics.observe(s,p,offline,now);
    const identity=sideName[p.team]+(names[role]||'身份待确认'),score='第 '+(s.round||1)+' 局 · '+(offline?'等待赛况':season?'控制度计分':coop?'占点 '+s.scores[0]+' / '+s.goal:'比分 '+s.scores[0]+' : '+s.scores[1]);
    if(season)text('event-name',s.mode==='league'?'2027 高校联盟赛':'2027 超级对抗赛');
    text('clock',offline?'--:--':mmss(s.remaining));text('stage',stage);text('round-score',score);text('identity',s.seats+' 人房 · '+identity+' · 我');syncHeader(s,p,offline,now,observation.trend);
    el('stage').dataset.state=offline?'stale':s.phase;
    setRoster(s,offline);updateLog(s,p,other,offline,observation.events);showSeatMenu(role,season,p);
    if(offline||observation.newSession){important.textContent='';importantUntil=0;}
    else if(observation.events.length){important.textContent=observation.events.slice(-2).join(' · ');importantUntil=now+3200;}
    else if(now>=importantUntil)important.textContent='';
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
    el('damage').style.opacity=String(offline||s.phase!=='playing'?0:metrics.strength(metrics.changes.get('own-hp'),now));
    text('second-label',narrowMain?'仿真全幅':'仿真窄视野');
    el('secondary-canvas').hidden=!secondaryAvailable || offline || p.heatLocked;
    el('secondary-wait').hidden=secondaryAvailable && !offline && !p.heatLocked;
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
  window.matchHud = {update,setSecondaryAvailable(available){secondaryAvailable=!!available;},reset(){previous=null;logs.length=0;metrics.reset();important.textContent='';importantUntil=0;}};
})();
