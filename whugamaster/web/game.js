'use strict';
(() => {
  const $ = id => document.getElementById(id);
  const scene = $('scene'), selfMap = $('mini'), largeMap = $('large-map');
  const field = new Image();
  field.src = '/field.png';
  const teams = ['#ff7468', '#67b5ff'];
  const storageKey = 'whugamaster.room.seat.v1';
  let venueReady = false, shopBusy = false, shopSeq = 0;
  let selectedPeer = null;
  let expandedMapSlot = null;
  const teamMates = (s, me) => s.players.filter(p=>p.team===me.team && p.slot!==me.slot).sort((a,b)=>a.role-b.role);
  const seasonMode = s => s.mode==='league' || s.mode==='outpost';
  let token = '', state = null, info = null, polling = false, sending = false;
  let yaw = 0, pitch = 0, seq = 0, view = '', peerVisible = true, peerLarge = false, fireTap = false, holdingFire = false;
  const pitchLimit = 75*Math.PI/180;
  const aimControl=new window.WhugaAimControl({pitchOffset:5*Math.PI/180,pitchLimit});
  const aimOwnsView=()=>assistEnabled && aimControl.active;
  const reticle=$('reticle');
  const reticleHud=window.WhugaReticleHud.create($('reticle-telemetry'));
  let aimQuality=null,aimQualityReceivedAt=-Infinity,aimQualityInitialAgeMs=Infinity,qualityTracking=false,aimReferenceSession=null;
  function clearAimQuality(){aimQuality=null;aimQualityReceivedAt=-Infinity;aimQualityInitialAgeMs=Infinity;qualityTracking=false;aimReferenceSession=null;reticleHud.resetReference();}
  const keybinds=window.whugaKeys, assistStatus=$('assist-status');
  const lookKeys = new Set(['ArrowLeft','ArrowRight','ArrowUp','ArrowDown']);
  let assistEnabled=false, lastPick=-Infinity, lastAimTick=-1, assistClient, aimPendingAt=-Infinity;
  function showAssistState(locked,detail='等待目标') {
    reticle.classList.toggle('plate-lock',locked);
    assistStatus.hidden=!assistEnabled;
    const caption='自瞄 · '+detail;
    if (assistEnabled && assistStatus.textContent!==caption) assistStatus.textContent=caption;
  }
  function setAssist(enabled) {
    assistEnabled=enabled;
    clearAimQuality();
    aimControl.reset();
    lastPick=-Infinity;lastAimTick=-1;
    if(assistClient)assistClient.suspend();
    drag=false;
    for(const key of lookKeys) down.delete(key);
    showAssistState(false);
  }
  function followGamePanel(s,now) {
    if(!assistEnabled)return;
    reticle.dataset.aimObserve='entered';
    const me=player(s,s.me);
    if(!isPlaying() || me.hp<=0 || me.heatLocked) {
      reticle.dataset.aimObserve='paused';
      pauseAssist();
      return;
    }
    // Observe and display the same authoritative game frame while R is active.
    // Enemy interpolation is reserved for the manually controlled view.
    if(assistClient.busy || s.tick===lastAimTick || now-lastPick<40){reticle.dataset.aimObserve='busy_or_same_tick';return;}
    lastPick=now;
    const o=window.whugaArena.observeMain(scene,s,yaw,pitch,narrowMain);
    if(!o){reticle.dataset.aimObserve='no_arena';return;}
    reticle.dataset.aimObserve='submitted';
    lastAimTick=s.tick;
    const active=token,round=s.round,lifeId=me.lifeId,viewKey=assistViewKey();
    const observation={schema:o.schema,camera:o.camera,yaw:o.yaw,pitch:o.pitch,armors:o.armors,
      time:s.tick/(s.simulation?.tickHz || 60)};
    void assistClient.step({observation,token:active,round,lifeId,viewKey,now,
      isCurrent:()=>assistEnabled && token===active && isPlaying() && state.round===round &&
        player(state,state.me).lifeId===lifeId && player(state,state.me).hp>0 &&
        !player(state,state.me).heatLocked && assistViewKey()===viewKey});
  }
  function assistViewKey(){
    // Only the player's already-known posture mode is a lifecycle boundary.
    // No eye height, engine position or physical velocity reaches inference.
    const low=!!state && player(state,state.me)?.stance==='low';
    return [narrowMain,scene.clientWidth,scene.clientHeight,low?'low':'standing'].join(':');
  }
  function pauseAssist(){
    clearAimQuality();
    aimControl.reset();
    if(assistClient)assistClient.suspend();
    lastPick=-Infinity;lastAimTick=-1;showAssistState(false);
  }
  let lastInput = 0, lastPoll = 0, lastNetwork = 0, lastFrame = 0, lastMainDraw = 0, lastPeerDraw = 0, lastMaps = 0;
  let hint = '', hintUntil = 0, flashUntil = 0, lastHp = 100, drag = false, focusOwned = true;
  // A click used for capture never doubles as a game action, even if held.
  let mouseMode = 'free', captureAttempt = 0;
  let intentionalUnlock = false, escapeMenuAt = -1000;
  const down = new Set();
  const driveKeys = new Set(['KeyW','KeyA','KeyS','KeyD']);
  const spinMoveHint='先按 Q 关闭小陀螺，再移动';
  let spinOrder=null;
  function spinBlocksDrive() {
    return spinOrder!==null || player(state,state.me).spinning;
  }
  let narrowMain=false, lastSecondaryDraw=0;
  let jumpTap=false, crouchTap=false;
  const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
  const heading = angle => Math.atan2(Math.sin(angle), Math.cos(angle));
  const player = (s, n) => s.players.find(p => p.slot === n);
  const signIn = () => !!token && !!state;
  const isPlaying = () => signIn() && state.phase === 'playing' && !view && !peerLarge && !document.hidden && focusOwned && performance.now()-lastNetwork<1400 && player(state,state.me).respawn <= 0;
  function message(text, seconds = 2.8) { hint = text; hintUntil = performance.now() + seconds * 1000; }
  const assistLabels={detecting:'正在确认',tracking:'预测跟随',temp_lost:'短暂丢失',lost:'等待目标'};
  assistClient=new window.WhugaAutoAimClient({
    // Host accepts observations up to 0.5 game seconds old and explicitly
    // predicts that delay. Include GPU projection time in this admission budget.
    maxAgeMs:500,
    onStatus:status=>{
      if(!assistEnabled)return;
      reticle.dataset.aimClient=JSON.stringify({status:status.status,ageMs:status.ageMs,message:status.message});
      if(['stale','detecting','temp_lost','lost','suspended','closed'].includes(status.status))reticleHud.resetReference();
      if(status.status==='processing')aimPendingAt=performance.now();
      if(status.status==='error') {setAssist(false);message(status.message+' 已恢复手动转头。',5);}
      else if(status.status==='stale')showAssistState(false,'处理稍慢，等待新帧');
    },
    onResult:(output,meta)=>{
      if(!assistEnabled || !isPlaying())return;
      if(meta.session!==aimReferenceSession){reticleHud.resetReference();aimReferenceSession=meta.session;}
      aimQuality=output.quality||null;
      aimQualityReceivedAt=performance.now();
      aimQualityInitialAgeMs=Number.isFinite(meta.ageMs)?Math.max(0,meta.ageMs-(Number.isFinite(output.predictionDelaySeconds)?output.predictionDelaySeconds*1000:0)):Infinity;
      qualityTracking=output.status==='tracking'&&output.matchedThisFrame!==false&&output.controlEligible!==false;
      aimControl.accept(output,performance.now(),meta);
      if(!qualityTracking||!aimControl.active)reticleHud.resetReference();
      reticle.dataset.aimResult=JSON.stringify({status:output.status,valid:output.valid,
        time:output.time,count:output.observationCount,matched:output.matchedThisFrame,lastMatchAge:output.lastMatchAge,
        controlEligible:output.controlEligible,ageMs:meta.ageMs,reason:aimControl.state.reason});
      // The marker denotes the predicted viewing direction, not an observed plate box.
      reticle.style.setProperty('--plate-w','18px');reticle.style.setProperty('--plate-h','18px');
      if(!aimControl.active)showAssistState(false,output.status==='detecting'?'正在确认 · 可手动转头':'寻找目标 · 可手动转头');
    }
  });

  // A duplicated browser tab can inherit sessionStorage. Only page reloads resume a seat.
  function remember(value) {
    try {
      if (value) sessionStorage.setItem(storageKey, JSON.stringify({token:value, seq,shopSeq}));
      else sessionStorage.removeItem(storageKey);
    } catch (_) { /* Private windows may disable storage. */ }
  }
  async function request(path, data) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 2000);
    try {
      const response = await fetch('/api/' + path, data === undefined
        ? {cache:'no-store', signal:controller.signal}
        : {method:'POST', cache:'no-store', signal:controller.signal, headers:{'Content-Type':'application/json'}, body:JSON.stringify(data)});
      const body = await response.json();
      if (!response.ok || body.error) {
        const err = new Error(body.error || ('房间返回 ' + response.status));
        err.status = response.status;
        throw err;
      }
      return body;
    } finally { clearTimeout(timer); }
  }
  function localNote(error) { return error.status ? error.message : '连不上房主。请确认游戏仍开着，两台电脑连的是同一个 WiFi。'; }
  function showLoadout() {
    if (!info) return;
    const role=Number($('role-select').value), infantry=role===3 || role===4;
    $('infantry-kit').hidden=!infantry;
    if (!infantry) return;
    const league=info.mode==='league';
    for (const profile of info.room.heatOptions) {
      $(profile.code+'-stats').textContent='上限 '+profile.limit+' · 每秒冷却 '+profile.cooling;
    }
    $('heat-select').querySelector('legend').textContent=league?'步兵热量档':'满级步兵热量档';
    $('chassis-picker').hidden=!league;
    $('level-note').textContent=league?'联盟赛固定属性 · 开局后锁定':'10 级热量 · 开局后锁定';
  }
  $('role-select').addEventListener('change',showLoadout);
  async function loadInfo() {
    try {
      info = await request('info');
      if (!venueReady) {
        $('lobby-note').textContent='首次进入，正在读取房主的三维场馆……';
        await window.whugaArena.load(info.mode==='league');
        venueReady=true; $('lobby-note').textContent='';
      }
      const league=info.mode==='league', cup=info.mode==='outpost';
      const leagueName=league?'2027 高校联盟赛':'2027 超级对抗赛';
      $('lobby-season').textContent=leagueName;
      document.querySelector('.map-preview img').alt=leagueName+'场馆俯视图';
      $('event-name').textContent=leagueName;
      $('mode-name').textContent=league?'三点控制赛':cup?'阵地争夺':info.mode==='coop'?'双人合作':'双人对抗';
      $('lobby-objective').textContent=league?'红方高地 · 中央区 · 蓝方高地':cup?'基地阵地 · 前哨阵地':'中央占领区';
      const seats=info.room.seats;
      const descriptions={league:'双方各 600 控制度。守住一处，对方每秒掉 1 点；每台车退场，己方掉 10 点。五分钟决胜。',outpost:'同时控制两处前哨阵地，每秒得 1 点。同时控制两处基地阵地，每秒得 3 点。基地被摧毁可提前决胜，七分钟到时先比累计控制度。',coop:'和队友一起占住中央区域，在四分钟内完成合作目标。',duel:'红蓝各一人，用光球争夺中央区域，四分钟后比较得分。'};
      $('description').textContent=seats+' 人房 · '+descriptions[info.mode];
      $('team-label').hidden=$('team-select').hidden=!seasonMode(info);
      for(const option of $('role-select').options)option.disabled=Number(option.value)!==0 && !info.room.roles.includes(Number(option.value));
      $('chassis-select').replaceChildren();
      for(const c of info.room.chassisOptions || [])
        $('chassis-select').add(new Option((c.code==='hp'?'血量优先':'功率优先')+' · '+c.hp+' 血',c.code));
      showLoadout();
      const addresses = (info.addresses || []).slice(0,1);
      $('addresses').replaceChildren();
      for (const address of addresses) {
        const row = document.createElement('code');
        row.className = 'address-value'; row.textContent = address;
        $('addresses').appendChild(row);
      }
      $('address-wrap').hidden = !addresses.length;
      $('join').disabled = false;
      return true;
    } catch (err) { $('lobby-note').textContent = (info && !venueReady) ? String(err.message || err) : localNote(err); return false; }
  }
  function clearInput() {
    down.clear(); holdingFire = false; fireTap = false; drag = false;
    jumpTap = crouchTap = false;
    lastInput = 0;
  }
  function releasePointer() {
    mouseMode='free';
    captureAttempt++;
    if (document.pointerLockElement===scene) { intentionalUnlock=true; document.exitPointerLock(); }
  }
  function detach(note = '') {
    spinOrder=null;
    setAssist(false);
    keybinds.cancelCapture();
    window.fieldPings.reset();
    window.whugaSeats.reset();
    selectedPeer=expandedMapSlot=null;
    window.whugaDriving.clear();
    window.matchHud.reset();
    releasePointer(); remember(''); token = ''; state = null; clearInput(); view = ''; peerLarge = false;
    $('match').hidden = true; $('lobby').hidden = false; $('lobby-note').textContent = note;
    $('join').disabled = !info;
  }
  async function leave() {
    const current = token;
    detach('已离开房间。');
    if (current) {
      try { await request('leave',{token:current}); } catch (_) { /* The server frees inactive seats. */ }
    }
  }
  async function enter() {
    $('join').disabled = true; $('lobby-note').textContent = '正在入座……';
    try {
      const selection={role:Number($('role-select').value),team:$('team-select').hidden?-1:Number($('team-select').value)};
      if(!$('infantry-kit').hidden) {
        selection.heatProfile=$('heat-select').querySelector('input:checked').value;
        if(!$('chassis-picker').hidden) selection.chassisProfile=$('chassis-select').value;
      }
      const seat = await request('join',selection);
      token = seat.token; seq = shopSeq = 0; remember(token); lastNetwork = performance.now();
      const first = await request('state?token='+encodeURIComponent(token)); applyState(first);
    } catch (err) {
      if (token) { await leave(); }
      $('lobby-note').textContent = localNote(err);
    } finally { $('join').disabled = false; }
  }
  function applyState(s) {
    const mine = player(s,s.me);
    const reset = !state || s.round !== state.round || state.phase !== s.phase;
    if(reset){selectedPeer=expandedMapSlot=null;window.whugaSeats.reset();}
    if (reset || mine.hp<=0 || spinOrder && (spinOrder.lifeId!==mine.lifeId || mine.spinSeq>=spinOrder.spinSeq)) spinOrder=null;
    const oldMine=state && player(state,state.me);
    if (reset || !oldMine || mine.lifeId!==oldMine.lifeId || (oldMine.respawn>0 && mine.respawn<=0)) {
      setAssist(false);
      yaw = mine.yaw; pitch = mine.pitch || 0; lastHp = mine.hp; clearInput();
    }
    // C changes the camera reference discontinuously. Reconfirm from new pixels
    // and discard pending old-posture results, while keeping the player's R intent.
    if(!reset && oldMine && mine.lifeId===oldMine.lifeId &&
       (mine.stance==='low')!==(oldMine.stance==='low'))pauseAssist();
    if (mine.hp<=0 && assistEnabled) setAssist(false);
    if (!state || s.phase !== state.phase || s.round !== state.round) {
      if (s.phase === 'ended') { keybinds.cancelCapture(); releasePointer(); view = ''; clearInput(); }
      if (s.phase === 'playing') {
        narrowMain = false;
        $('shop-status').textContent=''; delete $('ammo-packs').dataset.unit; selectedPeer=expandedMapSlot=null;
        window.whugaSeats.reset();
        message(s.mode==='league'?'开局 · 到补给区兑换弹量，争夺三处控制区':s.mode==='outpost'?'开局 · M 查看基地、前哨与各阵地的占领区':'比赛开始 · 争夺中央区域');
      }
      if (!state) { view = ''; peerVisible = true; peerLarge = false; }
    }
    if (mine.hp < lastHp && s.phase==='playing') flashUntil = performance.now()+430;
    lastHp = mine.hp;
    state = s; lastNetwork = performance.now();
    window.whugaDriving.accept(s,lastNetwork);
    window.fieldPings.snapshot(s);
    $('match').hidden = false; $('lobby').hidden = true;
  }
  async function poll() {
    if (!token || polling) return;
    const active = token;
    polling = true;
    try {
      const next = await request('state?token='+encodeURIComponent(active));
      if (active === token) {
        applyState(next);
        // Observe the newly received snapshot before another full render. The
        // rAF path otherwise repeatedly observes the previous, already old tick.
        if(assistEnabled) {
          const observedAt=performance.now(),visual=window.whugaDriving.sample(state,observedAt);
          followGamePanel({...state,players:state.players.map(p=>({...p,
            roll:visual.players.find(v=>v.slot===p.slot)?.roll || [0,0,0,0]}))},observedAt);
        }
      }
    } catch (err) {
      if(assistEnabled)reticle.dataset.aimPoll=err.message;
      if (active === token && (err.status === 401 || err.status === 403 || err.status === 404 || err.status === 410)) detach('座位已释放，请重新加入。');
    } finally { polling = false; }
  }
  async function sendInput(now, force = false) {
    if (!signIn() || (!force && sending)) return;
    const active = token, allowed = isPlaying();
    let keys = 0;
    if (allowed) {
      if (down.has('KeyW')) keys |= 1; if (down.has('KeyS')) keys |= 2;
      if (down.has('KeyA')) keys |= 4; if (down.has('KeyD')) keys |= 8;
    }
    const fire = allowed && (holdingFire || fireTap);
    fireTap = false; lastInput = now;
    const command = {token:active,seq:++seq,keys,turn:yaw,pitch,fire,jump:allowed && jumpTap,crouch:allowed && crouchTap};
    if(spinOrder) Object.assign(command,spinOrder);
    jumpTap = crouchTap = false;
    if (!force) sending = true;
    try { await request('input', command); }
    catch (_) { /* State polling reports connection status. */ }
    finally { if (!force) sending = false; }
  }
  function stopAndSend() { clearInput(); if (signIn()) void sendInput(performance.now(),true); }
  function toggleView(next) {
    if (!signIn() || state.phase === 'ended') return;
    window.whugaSeats.peek.cancel();
    view = view === next ? '' : next;
    pauseAssist();
    if (view!=='menu') keybinds.cancelCapture();
    window.fieldPings.cancel();
    stopAndSend(); releasePointer(); updateHud(performance.now());
    if (!view) scene.focus();
  }
  function togglePeer() {
    if (!signIn() || !teamMates(state,player(state,state.me)).length || view) return;
    peerVisible = true; peerLarge = !peerLarge;
    if (peerLarge) { pauseAssist();releasePointer(); stopAndSend(); }
    updateHud(performance.now());
  }
  window.whugaSeats.bind((slot,expand,mapTile)=>window.chooseMate(slot,expand,mapTile));
  $('join').onclick = enter;
  $('exit').onclick = leave; $('finish-exit').onclick = leave;
  $('restart').onclick = async () => {
    $('restart').disabled = true;
    try { await request('restart',{token}); await poll(); }
    catch (err) { $('result-score').textContent=localNote(err); }
    finally { $('restart').disabled = false; }
  };
  $('menu-btn').onclick = () => toggleView('menu'); $('resume').onclick = () => toggleView('menu');
  $('mini-btn').onclick = () => toggleView('map'); $('map-close').onclick = () => toggleView('map');
  window.fieldPings.bind(async (command) => {
    const active = token;
    const payload = {...command,token:active};
    try { await request('ping', payload); }
    catch (e) {
      if (e.status || token!==active || state?.round!==command.round) throw e;
      await request('ping', payload);
    }
    if (active===token) await poll();
  },()=>{stopAndSend();releasePointer();});
  // Live teammate tiles are created from the current room roster.
  $('fullscreen').onclick = async () => {
    try {
      if (document.fullscreenElement) await document.exitFullscreen();
      else await document.documentElement.requestFullscreen();
    } catch (_) { $('room-recap').textContent='这台浏览器请按 F11 切换全屏。'; }
  };
  window.addEventListener('keydown', e => {
    if (keybinds.handleKeyDown(e)) return;
    if (!signIn() || e.isComposing || e.ctrlKey || e.altKey || e.metaKey) return;
    if (view==='menu' && e.code!=='Escape') return;
    if (e.code===keybinds.code('assist') && isPlaying()) {
      e.preventDefault();
      if (!e.repeat) {
        setAssist(!assistEnabled);
        if (!assistEnabled) message('自瞄已关闭 · 可以手动转头',1.2);
      }
      return;
    }
    if(e.code==='KeyP' && !view && state.phase==='playing'){
      e.preventDefault();if(!e.repeat)window.fieldPings.armMini();return;
    }
    if(e.code==='KeyQ' && isPlaying()) {
      e.preventDefault();
      if(e.repeat) return;
      const mine=player(state,state.me);
      const next=!(spinOrder ? spinOrder.spinEnabled : mine.spinning);
      if(next && mine.stance!=='standing') {message('先落地并恢复站姿，再按 Q');return;}
      spinOrder={round:state.round,lifeId:mine.lifeId,spinSeq:(spinOrder?.spinSeq ?? mine.spinSeq)+1,spinEnabled:next};
      for(const key of driveKeys) down.delete(key);
      jumpTap=crouchTap=false;
      void sendInput(performance.now(),true);
      return;
    }
    const jumpKey=e.code===keybinds.code('jump'), crouchKey=e.code===keybinds.code('crouch');
    if(isPlaying() && (driveKeys.has(e.code) || jumpKey || crouchKey) && spinBlocksDrive()) {
      e.preventDefault();
      if(!e.repeat) message(spinMoveHint);
      return;
    }
    if (jumpKey || crouchKey) {
      if (!isPlaying()) return;
      e.preventDefault();
      if (e.repeat) return;
      const role=player(state,state.me).role, jumper=role===1 || role===3;
      if (jumpKey && jumper) jumpTap=true;
      else if (crouchKey && !jumper) crouchTap=true;
      else message(jumper?'本岗位按 '+keybinds.label('jump')+' 跳跃':'本岗位按 '+keybinds.label('crouch')+' 降低车身或起身');
      return;
    }
    if (e.code==='KeyH' && !e.repeat) { swapCameras(); return; }
    if (['KeyM','KeyK','KeyL','Escape'].includes(e.code)) {
      if (e.repeat) return;
      e.preventDefault();
      if (e.code==='Escape' && window.fieldPings.cancel()) return;
      if (e.code==='Escape' && performance.now()-escapeMenuAt>130) { if (peerLarge && !view) togglePeer(); else toggleView(view || 'menu'); }
      if (e.code==='KeyM' && view!=='menu') {
        const wasOpen=view==='map';
        toggleView('map');
        window.whugaSeats.peek.press(wasOpen,window.whugaSeats.holdEnabled(),performance.now());
      }
      if (e.code==='KeyL') togglePeer();
      if (e.code==='KeyK' && !view && teamMates(state,player(state,state.me)).length) { peerLarge=false; peerVisible=!peerVisible; updateHud(performance.now()); }
      return;
    }
    if (isPlaying() && (driveKeys.has(e.code) || lookKeys.has(e.code))) {
      e.preventDefault();
      if(!e.repeat && !(aimOwnsView() && lookKeys.has(e.code))) down.add(e.code);
    }
  });
  window.addEventListener('keyup', e => {
    down.delete(e.code);
    if(e.code==='KeyM' && window.whugaSeats.peek.release(view==='map',performance.now()))toggleView('map');
  });
  window.addEventListener('blur', () => { window.whugaSeats.peek.cancel(); keybinds.cancelCapture(); focusOwned=false; pauseAssist();releasePointer(); stopAndSend(); });
  window.addEventListener('focus', () => { focusOwned=true; });
  document.addEventListener('visibilitychange', () => { if (document.hidden) { pauseAssist();releasePointer(); stopAndSend(); } });
  window.addEventListener('pagehide', event => {
    if(event.persisted)pauseAssist();else assistClient.close();
    if (token) { remember(token); releasePointer(); stopAndSend(); }
  });
  window.addEventListener('resize',pauseAssist);
  scene.addEventListener('contextmenu', e=>e.preventDefault());
  function enableDragMode(attempt) {
    if (attempt!==captureAttempt || mouseMode!=='requesting' || !isPlaying()) return;
    mouseMode='drag';
    message('中键拖动或方向键看四周，'+keybinds.label('assist')+' 开关自瞄');
  }
  scene.addEventListener('mousedown', e=>{
    if (view || peerLarge || !isPlaying()) return;
    if (e.button===2) { e.preventDefault();return; }
    if(window.fieldPings.cancel()){e.preventDefault();return;}
    scene.focus();
    if (e.button===1) { e.preventDefault();drag=!aimOwnsView();return; }
    if (e.button!==0) return;
    if ((mouseMode==='captured' && document.pointerLockElement===scene) || mouseMode==='drag') {
      holdingFire=true; fireTap=true;
      return;
    }
    if (mouseMode==='requesting') return;
    if (document.pointerLockElement===scene) { mouseMode='captured'; return; }
    mouseMode='requesting';
    const attempt=++captureAttempt;
    try {
      const promise=scene.requestPointerLock();
      if (promise) promise.catch(()=>enableDragMode(attempt));
    } catch (_) { enableDragMode(attempt); }
  });
  window.addEventListener('mouseup',e=>{ if(e.button===0)holdingFire=false; if(e.button===1)drag=false; });
  scene.addEventListener('auxclick',e=>e.preventDefault());
  window.addEventListener('mousemove',e=>{
    if (aimOwnsView() || !isPlaying() || (!drag && document.pointerLockElement!==scene)) return;
    yaw=heading(yaw+e.movementX*.0028);
    pitch=clamp(pitch-e.movementY*.0028,-pitchLimit,pitchLimit);
  });
  document.addEventListener('pointerlockerror',()=>enableDragMode(captureAttempt));
  document.addEventListener('pointerlockchange',()=>{
    if (document.pointerLockElement===scene) {
      if (mouseMode==='free' || !isPlaying()) { releasePointer(); return; }
      mouseMode='captured'; intentionalUnlock=false; return;
    }
    const lostCapture=mouseMode==='captured';
    mouseMode='free';
    stopAndSend();
    // Some browsers reserve Esc for releasing the pointer and do not send keydown.
    if (lostCapture && !intentionalUnlock && focusOwned && !document.hidden && signIn() && state.phase==='playing' && !view) {
      escapeMenuAt=performance.now(); toggleView('menu');
    }
    intentionalUnlock=false;
  });

  function sizeCanvas(canvas, w, h) {
    w=Math.max(1,Math.round(w)); h=Math.max(1,Math.round(h));
    if (canvas.width !== w || canvas.height !== h) { canvas.width=w; canvas.height=h; }
  }
  function fitCanvas(canvas,maxWidth,ratio) {
    const box=canvas.getBoundingClientRect();
    const w=Math.min(maxWidth, box.width*Math.min(devicePixelRatio||1,1.5));
    sizeCanvas(canvas,w,ratio ? w*ratio : w*box.height/Math.max(1,box.width));
  }
  function drawMap(canvas,s) {
    const w=s.world.width,d=s.world.depth, mine=player(s,s.me);
    fitCanvas(canvas,canvas===largeMap?1150:350,field.naturalHeight/field.naturalWidth || (s.mode==='league'?723/1060:499/903));
    const W=canvas.width,H=canvas.height,ctx=canvas.getContext('2d');
    ctx.save();
    if(canvas===largeMap)window.whugaSeats.applyMapTransform(ctx,W,H);
    ctx.save();ctx.fillStyle='#49565a';ctx.fillRect(0,0,W,H);
    if(mine.team===1){ctx.translate(W,H);ctx.rotate(Math.PI);}
    if(field.complete&&field.naturalWidth) ctx.drawImage(field,0,0,W,H);
    ctx.fillStyle='#11171b49';ctx.fillRect(0,0,W,H);
    const zones=s.zones && s.zones.length ? s.zones : [s.center];
    for(const zone of zones)for(const point of zone.points || [zone]) {
      const x=point.x/w*W, y=point.z/d*H, rx=(zone.rx||zone.r)/w*W, rz=(zone.rz||zone.r)/d*H;
      ctx.strokeStyle=zone.contested?'#ffe592':zone.owner===0?teams[0]:zone.owner===1?teams[1]:'#ffd394';
      ctx.fillStyle=ctx.strokeStyle+'50';ctx.lineWidth=Math.max(1,W*.0035);
      ctx.beginPath();
      if(point.outline?.length){
        for(const ring of [point.outline,point.hole||[]]){
          ring.forEach((v,i)=>ctx[i?'lineTo':'moveTo'](v.x/w*W,v.z/d*H));
          if(ring.length)ctx.closePath();
        }
      }else if(zone.shape==='rect')ctx.rect(x-rx,y-rz,rx*2,rz*2);
      else ctx.ellipse(x,y,rx,rz,0,0,Math.PI*2);
      ctx.fill('evenodd');ctx.stroke();
    }
    for(const base of s.supplies || []) {
      const x=base.x/w*W,y=base.z/d*H,rx=(base.rx||base.r)/w*W,rz=(base.rz||base.r)/d*H;
      ctx.strokeStyle=teams[base.team];ctx.fillStyle='#132827ad';ctx.beginPath();ctx.ellipse(x,y,rx,rz,0,0,Math.PI*2);
      ctx.fill();ctx.stroke();ctx.strokeStyle='#e3ffe7';ctx.beginPath();
      const n=Math.max(2,Math.min(rx,rz)*.55);ctx.moveTo(x-n,y);ctx.lineTo(x+n,y);ctx.moveTo(x,y-n);ctx.lineTo(x,y+n);ctx.stroke();
    }
    ctx.restore();
    const occupiedLabels=[];
    if(canvas===largeMap)for(const zone of s.zones||[])for(const node of s.mode==='outpost'?zone.points:[zone]){
      const uv=window.fieldPings.project(node,s.world,mine.team),x=uv.u*W,y=uv.v*H;
      ctx.save();ctx.font='bold 15px "Microsoft YaHei",sans-serif';ctx.textAlign='center';ctx.fillStyle='#172027dc';
      const status=zone.contested?'争夺中':zone.owner<0?'中立':['红控','蓝控'][zone.owner];
      const label=s.mode==='outpost'?(zone.home===0?'R ':'B ')+(node.name||'占领点')+' · '+status:zone.name+' · '+status;
      const len=ctx.measureText(label).width+8;
      const left=clamp(x-len/2,0,W-len);
      let top=clamp(y+14,0,H-23);
      if(s.mode==='outpost'){
        for(const offset of [14,-34,40,-60,66,-86]){
          top=clamp(y+offset,0,H-23);
          if(occupiedLabels.every(r=>left+len+3<r.x || left>r.x+r.w+3 || top+24<r.y || top>r.y+24))break;
        }
        occupiedLabels.push({x:left,y:top,w:len});
        ctx.strokeStyle='#ddedeccc';ctx.lineWidth=1;ctx.beginPath();ctx.moveTo(x,y);
        ctx.lineTo(clamp(x,left+3,left+len-3),top>y?top:top+21);ctx.stroke();
      }
      ctx.fillRect(left,top,len,22);ctx.fillStyle='#fff';ctx.fillText(label,left+len/2,top+16);ctx.restore();
    }
    const full=canvas===largeMap;
    const marker=Math.max(full ? 9 : 6, W*(full ? 0.010 : 0.028));
    if(full) for(const site of (s.practice||[])) {
      const uv=window.fieldPings.project(site,s.world,mine.team),x=uv.u*W,y=uv.v*H;
      ctx.save();ctx.fillStyle='#162529dd';ctx.strokeStyle='#ffd588';ctx.lineWidth=1.8;
      ctx.font='bold '+Math.max(12,Math.round(W*.012))+'px "Microsoft YaHei",sans-serif';
      ctx.textBaseline='middle'; const label=site.kind==='jump'?'跳跃':'通洞';
      const width=ctx.measureText(label).width+8;
      ctx.beginPath();ctx.arc(x,y,4,0,2*Math.PI);ctx.stroke();
      const left=x+width+8<W?x+7:x-width-7;
      ctx.fillRect(left,y-9,width,18);ctx.fillStyle='#ffdc9d';ctx.fillText(label,left+4,y);ctx.restore();
    }
    for(const p of s.players) {
      const position=window.whugaSeats.pointState(p,performance.now()-lastNetwork);
      if(!position.hasPosition || p.respawn>0) continue;
      const uv=window.fieldPings.project(p,s.world,mine.team),x=uv.u*W,y=uv.v*H;
      ctx.save();ctx.translate(x,y);
      if(position.stale)ctx.globalAlpha=.35;
      if(p.slot===selectedPeer && p.team===mine.team){
        ctx.strokeStyle='#5cefcd';ctx.lineWidth=2.5;ctx.strokeRect(-marker-4,-marker-4,marker*2+8,marker*2+8);
      }
      ctx.beginPath();ctx.arc(0,0,marker,0,Math.PI*2);
      ctx.fillStyle=p.team?'#2574a1':'#af4147';ctx.fill();
      ctx.lineWidth=1.5;ctx.strokeStyle=p.slot===s.me?'#ffd46d':'#e6e7e2';ctx.stroke();
      ctx.textAlign='center';ctx.textBaseline='middle';ctx.fillStyle='#fff';
      ctx.font='bold '+Math.round(marker*1.4)+'px "Microsoft YaHei",sans-serif';
      ctx.fillText(p.role===1?'重':p.role===7?'哨':'步',0,0);
      {
        const text=(p.team?'蓝':'红')+p.role+(p.slot===s.me?' 我':'');
        ctx.font='bold '+Math.round(marker*(full?1.3:1.05))+'px "Microsoft YaHei",sans-serif';
        const tw=ctx.measureText(text).width+6;
        let label;
        for(const [dx,dy] of [[marker+3,-marker],[-marker-tw-3,-marker],[marker+3,-3*marker-3],[-marker-tw-3,marker+3],[marker+3,3*marker+3],[-marker-tw-3,-5*marker-6]]){
          label={x:clamp(x+dx,0,W-tw),y:clamp(y+dy,0,H-2*marker),w:tw,h:2*marker};
          if(occupiedLabels.every(r=>label.x+label.w+2<r.x||label.x>r.x+r.w+2||label.y+label.h+2<r.y||label.y>r.y+(r.h||24)+2))break;
        }
        occupiedLabels.push(label);
        const tx=label.x-x,ty=label.y-y;
        ctx.fillStyle='#121a1dd9';ctx.fillRect(tx,ty,tw,2*marker);
        ctx.textAlign='left';ctx.fillStyle=p.slot===s.me?'#ffdb86':'#fff';ctx.fillText(text,tx+3,ty+marker);
      }
      ctx.restore();
    }
    window.fieldPings.draw(ctx,s,mine,full);
    ctx.restore();
  }
  function updateHud(now) {
    if (!signIn()) return;
    const evaluatedQuality=window.WhugaAimQuality.evaluate(aimQuality,{yaw,pitch:pitch-5*Math.PI/180,
      ageSeconds:(aimQualityInitialAgeMs+Math.max(0,now-aimQualityReceivedAt))/1000,
      projectileRule:state.simulation?.inheritShooterMotion===true?'muzzle-relative-with-motion':'world-fixed-no-motion'});
    reticleHud.update({player:player(state,state.me),quality:evaluatedQuality,
      qualityAgeMs:aimQualityInitialAgeMs+Math.max(0,now-aimQualityReceivedAt),
      referenceSession:aimReferenceSession,
      assist:assistEnabled,tracking:qualityTracking&&aimControl.active,offline:now-lastNetwork>1400});
    window.fieldPings.controls(view,now-lastNetwork>1400);
    window.matchHud.update({
      state, player:player(state,state.me), others:teamMates(state,player(state,state.me)), selectedPeer,
      other:teamMates(state,player(state,state.me)).find(p=>p.slot===selectedPeer)||teamMates(state,player(state,state.me))[0]||state.players.find(p=>p.slot!==state.me), info, now,
      offline:now-lastNetwork>1400, hint:now<hintUntil?hint:'', flash:now<flashUntil,
      view, peerVisible, peerLarge, narrowMain, shopBusy
    });
    window.whugaSeats.update({state,player:player(state,state.me),others:teamMates(state,player(state,state.me)),
      view,peerVisible,peerLarge,selectedPeer,expandedMapSlot,now,networkAgeMs:now-lastNetwork});
  }
  function swapCameras() {
    if (!signIn() || view || state.phase === 'ended') return;
    narrowMain = !narrowMain;
    pauseAssist();
    lastMainDraw = lastSecondaryDraw = 0;
    updateHud(performance.now());
  }
  $('camera-btn').onclick = swapCameras;
  window.chooseMate=(slot,expand=true,mapTile=false)=>{
    if(!signIn() || !teamMates(state,player(state,state.me)).some(q=>q.slot===slot))return;
    if(expand && mapTile){expandedMapSlot=expandedMapSlot===slot?null:slot;}
    const same=selectedPeer===slot && peerLarge;
    selectedPeer=slot;peerVisible=true;
    if(expand && !mapTile)peerLarge=!same;
    if(peerLarge){pauseAssist();releasePointer();stopAndSend();}
    updateHud(performance.now());
  };
  async function shop(item) {
    if(!signIn() || shopBusy)return;
    const me=player(state,state.me), round=state.round;
    const rounds=$('ammo-packs').valueAsNumber;
    const packs=item==='ammo'?rounds/(me.role===1?1:10):1;
    const cost=item==='revive'?me.buybackCost:10*packs;
    if(item==='ammo' && (!Number.isSafeInteger(packs) || packs<1 || packs>me.maxAmmoPacks || $('buy-ammo').disabled))return;
    if(item==='revive' && !confirm('立即复活需要 '+cost+' 金币，队内余额 '+state.coins[me.team]+'。确认兑换？'))return;
    const active=token;
    shopBusy=true;
    updateHud(performance.now());
    try{
      const next=++shopSeq; remember(active);
      const order={token:active,item,seq:next,round,cost,packs};
      try { await request('shop',order); }
      catch(e) {
        if(e.status || active!==token || state?.round!==round)throw e;
        // A response can be lost after the room has accepted the purchase.
        await request('shop',order);
      }
      if(active===token && state?.round===round){$('shop-status').textContent=item==='ammo'?'已换 '+rounds+' 发，花费 '+cost+' 金币':'已兑换复活';await poll();}
    } catch(e){if(active===token && state?.round===round)$('shop-status').textContent=localNote(e);}
    finally {shopBusy=false;updateHud(performance.now());}
  }
  $('ammo-presets').addEventListener('click',e=>{
    const button=e.target.closest('button[data-packs]');
    if(!button || button.disabled)return;
    $('ammo-packs').value=Number(button.dataset.packs)*Number($('ammo-packs').step);
    updateHud(performance.now());
  });
  $('ammo-packs').addEventListener('input',()=>updateHud(performance.now()));
  $('buy-ammo').onclick=e=>{if(e.detail<2)void shop('ammo');};
  $('buy-revive').onclick=()=>shop('revive');
  // Keep a stable presentation clock if rAF arrives a few milliseconds late.
  // A missed whole period is skipped, never replayed as a burst.
  function updateClock(now,last,interval) { return now-(now-last)%interval; }
  function frame(now) {
    requestAnimationFrame(frame);
    if(!signIn() || document.hidden){lastFrame=now;return;}
    const dt=clamp((now-lastFrame)/1000,0,.09);lastFrame=now;
    if(assistEnabled && isPlaying()) {
      const control=aimControl.step({yaw,pitch},dt,now);
      yaw=heading(control.yaw);pitch=clamp(control.pitch,-pitchLimit,pitchLimit);
      showAssistState(control.active,control.active?(control.mode==='coasting'?'短暂遮挡':'预测跟随'):'寻找目标 · 可手动转头');
    }
    if(isPlaying() && !aimOwnsView()) {
      yaw=heading(yaw+(Number(down.has('ArrowRight'))-Number(down.has('ArrowLeft')))*dt*2.3);
      pitch=clamp(pitch+(Number(down.has('ArrowUp'))-Number(down.has('ArrowDown')))*dt*1.65,-pitchLimit,pitchLimit);
    }
    if(now-lastInput>=50) void sendInput(now);
    if(now-lastPoll>=60) {lastPoll=now;void poll();}
    const display=window.whugaDriving.sample(state,now);
    const mainDisplay=assistEnabled ? {...state,players:state.players.map(p=>({...p,roll:display.players.find(v=>v.slot===p.slot)?.roll}))} : display;
    // Give a just-sent observation a short event-loop window to return before
    // synchronous WebGL readback/draws can age it. Input/state traffic continues;
    // a slow request cannot pause drawing longer than this 100 ms budget.
    if(assistEnabled && assistClient.busy && now-aimPendingAt<100)return;
    if(now-lastMainDraw>=30) {
      lastMainDraw=now;updateHud(now);
      if(!view && state.phase!=='ended' && !player(state,state.me).heatLocked) window.whugaArena.draw(scene,mainDisplay,state.me,yaw,1600,narrowMain,pitch);
    }
    if (!view && !player(state,state.me).heatLocked && state.phase !== 'ended' && now-lastSecondaryDraw >= 180) {
      lastSecondaryDraw=updateClock(now,lastSecondaryDraw,180); window.matchHud.setSecondaryAvailable(true);
      window.whugaArena.draw($('secondary-canvas'), display, state.me, yaw, 360, !narrowMain,pitch);
    }
    if(now-lastMaps>=90) {
      lastMaps=now; drawMap(view==='map'?largeMap:selfMap,state);
    }
    if(now-lastPeerDraw>=100 && now-lastNetwork<=1400){
      lastPeerDraw=updateClock(now,lastPeerDraw,100);
      for(const canvas of document.querySelectorAll('canvas[data-peer-slot]')){
        const peer=player(display,Number(canvas.dataset.peerSlot));
        if(!peer || !peer.online || peer.hp===0 || peer.heatLocked || !canvas.getBoundingClientRect().width)continue;
        const expanded=canvas.closest('.expanded,.large');
        window.whugaArena.draw(canvas,display,peer.slot,peer.yaw,expanded?800:280,false);
        canvas.dataset.lastFrameAt=String(now);
      }
    }
  }
  // Background tabs keep their seat but never hold input.
  setInterval(()=>{ if(token && document.hidden) void poll(); },1200);
  (async()=>{
    if(!await loadInfo()){ const retry=setInterval(async()=>{ if(await loadInfo()) clearInterval(retry); },3000); }
    try {
      const nav=performance.getEntriesByType('navigation')[0];
      const old=JSON.parse(sessionStorage.getItem(storageKey)||'null');
      if(venueReady && nav && nav.type==='reload' && old && old.token) {
        token=old.token;seq=(Number(old.seq)||0)+2;shopSeq=Number(old.shopSeq)||0;
        const saved=await request('state?token='+encodeURIComponent(token));applyState(saved);
      } else remember('');
    } catch (_) { detach(); }
    requestAnimationFrame(frame);
  })();
})();
