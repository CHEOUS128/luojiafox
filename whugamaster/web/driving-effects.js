'use strict';

// Only the display is interpolated. Controls, map markers and the HUD keep the latest room state.
window.whugaDriving = (() => {
  const wheelSigns = [[-1,-1],[-1,1],[1,-1],[1,1]];
  const lerp = (a,b,t) => a+(b-a)*t;
  const arc = (a,b) => Math.atan2(Math.sin(b-a),Math.cos(b-a));
  const zeroRoll = () => [0,0,0,0];
  let samples = [], current, lastPaint, paintTime;
  const alive = p => p.online && p.hp>0 && !p.respawn;
  function sameBody(a,b) {
    return a && b && alive(a) && alive(b) && a.role===b.role && a.team===b.team && a.lifeId===b.lifeId;
  }
  function wheels(a,b,scaleX,scaleZ) {
    if (!sameBody(a,b)) return zeroRoll();
    const change=arc(a.bodyYaw,b.bodyYaw), yaw=a.bodyYaw+change*.5;
    const dx=(b.x-a.x)*scaleX, dz=(b.z-a.z)*scaleZ;
    const forward=dx*Math.cos(yaw)+dz*Math.sin(yaw), right=-dx*Math.sin(yaw)+dz*Math.cos(yaw);
    const halfWidth=(b.role===1?.332:b.role===4?.267:.297)*b.bodyScale;
    const radius=.125*b.bodyScale;
    // Alternating rollers make sideways motion visible as well as forward/backward motion.
    return wheelSigns.map(([side,end],i)=>a.roll[i]+(forward+side*end*right-side*halfWidth*change)/radius);
  }
  function clear() { samples=[]; current=null; lastPaint=null; paintTime=undefined; }
  function accept(s,time) {
    if (!current || current.round!==s.round || current.phase!==s.phase || current.me!==s.me ||
        time-samples[samples.length-1].time>240 || s.tick<current.tick) clear();
    const old=current;
    const league=s.mode==='league';
    const players=s.players.map(p=>{
      const prior=old?.players.find(v=>v.slot===p.slot);
      return {...p,roll:wheels(prior,p,league?.126:.28,(league?8.6:16)/60)};
    });
    current={...s,players};
    if (samples.length && s.tick===old.tick) samples.pop();
    samples.push({state:current,time});
    if(samples.length>5)samples.shift();
    lastPaint=null;
    if (s.phase==='playing' && old) {
      const p=players.find(v=>v.slot===s.me), prior=old.players.find(v=>v.slot===s.me);
      if(sameBody(prior,p)){
        if(p.contactSeq!==prior.contactSeq) play(p.contactKind==='scrape'?'scrape':'bump');
        if(p.landSeq!==prior.landSeq) play('land');
      }
    }
  }
  function sample(raw,now) {
    if(!current)return raw;
    if(paintTime===now && lastPaint)return lastPaint;
    paintTime=now;
    const time=now-75;
    let index=samples.findIndex(v=>v.time>=time);
    if(index<0) return lastPaint=current;
    const after=samples[index], before=samples[Math.max(0,index-1)];
    const t=after===before?1:Math.max(0,Math.min(1,(time-before.time)/(after.time-before.time)));
    // Both sides of a close contact must be drawn at the same instant. Keep
    // the local vehicle and its neighbours on the authoritative room pose.
    const mine=current.players.find(p=>p.slot===raw.me), league=raw.mode==='league';
    const sx=league?.126:.28, sz=(league?8.6:16)/60;
    const players=current.players.map(latest=>{
      if(latest.slot===raw.me)return latest;
      if(alive(mine) && Math.abs(latest.y-mine.y)<Math.max(mine.bodyHeight,latest.bodyHeight) &&
          Math.hypot((latest.x-mine.x)*sx,(latest.z-mine.z)*sz)<.65*(mine.bodyScale+latest.bodyScale)+.2)return latest;
      const b=after.state.players.find(v=>v.slot===latest.slot), a=before.state.players.find(v=>v.slot===latest.slot);
      if(!sameBody(a,b)||!sameBody(b,latest)||a.contactSeq!==latest.contactSeq||a.landSeq!==latest.landSeq ||
          a.stance!==latest.stance || Math.abs(a.groundY-latest.groundY)>.09)return latest;
      return {...latest,x:lerp(a.x,b.x,t),y:lerp(a.y,b.y,t),z:lerp(a.z,b.z,t),
        yaw:a.yaw+arc(a.yaw,b.yaw)*t,bodyYaw:a.bodyYaw+arc(a.bodyYaw,b.bodyYaw)*t,pitch:lerp(a.pitch,b.pitch,t),
        groundY:lerp(a.groundY,b.groundY,t),roll:b.roll.map((v,i)=>lerp(a.roll[i],v,t))};
    });
    return lastPaint={...current,players};
  }

  let audio, master, noise, volume=.36, muted=false;
  try {
    const stored=JSON.parse(localStorage.getItem('whuga.drive.sound.v1'));
    if (stored && Number.isFinite(stored.volume)) volume=Math.min(1,Math.max(0,stored.volume));
    if(stored)muted=stored.muted===true;
  } catch (_) { /* Browser storage is optional on the LAN. */ }
  const slider=document.getElementById('drive-volume'), mute=document.getElementById('drive-mute');
  function controls(save) {
    slider.value=Math.round(volume*100);
    slider.setAttribute('aria-valuetext',slider.value+'%');
    mute.checked=muted;
    if(master) master.gain.setTargetAtTime(muted||document.hidden?0:volume,audio.currentTime,.008);
    if(save)try {localStorage.setItem('whuga.drive.sound.v1',JSON.stringify({volume,muted}));} catch (_) {}
  }
  controls(false);
  slider.addEventListener('input',()=>{volume=Number(slider.value)/100;controls(true);});
  mute.addEventListener('change',()=>{muted=mute.checked;controls(true);});
  function unlock(){
    if(muted||document.hidden||!window.AudioContext)return;
    try {
      if(!audio){
        audio=new AudioContext();master=audio.createGain();master.connect(audio.destination);
        noise=audio.createBuffer(1,Math.round(audio.sampleRate*.19),audio.sampleRate);
        const values=noise.getChannelData(0);
        for(let i=0;i<values.length;i++)values[i]=2*Math.random()-1;
        controls(false);
      }
      if(audio.state==='suspended')void audio.resume().catch(()=>{});
    } catch (_) { /* Driving remains available without an audio device. */ }
  }
  document.addEventListener('pointerdown',unlock);
  document.addEventListener('keydown',unlock);
  document.addEventListener('visibilitychange',()=>controls(false));
  function play(kind){
    if(!audio||audio.state!=='running'||muted||!volume||document.hidden)return;
    const now=audio.currentTime, scrape=kind==='scrape', land=kind==='land';
    const duration=scrape?.12:land?.16:.10;
    const envelope=audio.createGain();
    envelope.gain.setValueAtTime(.0001,now);
    envelope.gain.exponentialRampToValueAtTime(scrape?.13:land?.29:.24,now+.006);
    envelope.gain.exponentialRampToValueAtTime(.0001,now+duration);
    envelope.connect(master);
    const filter=audio.createBiquadFilter(),source=scrape?audio.createBufferSource():audio.createOscillator();
    if(scrape){source.buffer=noise;filter.type='bandpass';filter.frequency.value=1050;filter.Q.value=.85;}
    else {
      source.type='triangle';source.frequency.setValueAtTime(land?95:190,now);
      source.frequency.exponentialRampToValueAtTime(land?43:66,now+duration);
      filter.type='lowpass';filter.frequency.value=land?730:1250;
    }
    source.connect(filter);filter.connect(envelope);
    source.onended=()=>{source.disconnect();filter.disconnect();envelope.disconnect();};
    source.start(now);source.stop(now+duration);
  }
  return {accept,sample,clear};
})();
