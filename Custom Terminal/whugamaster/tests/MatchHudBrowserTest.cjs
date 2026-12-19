'use strict';
// Replay host snapshots into the display only; not a full game/F11 or aim acceptance.
// Usage: node tests/MatchHudBrowserTest.cjs host-snapshots.json output-directory
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {chromium}=require('playwright');
const root=path.resolve(__dirname,'..'),[input,out]=process.argv.slice(2).map(x=>path.resolve(x));
const records=JSON.parse(fs.readFileSync(input,'utf8'));
const font=fs.readFileSync(path.join(root,'..','luojiamaster','源码','resources','zcool.ttf')).toString('base64');
async function main(){
 fs.mkdirSync(out,{recursive:true});
 const browser=await chromium.launch({channel:'msedge',headless:true});
 const results=[];
 try{
  for(const viewport of [{width:1920,height:1080},{width:1280,height:720}]){
   const page=await browser.newPage({viewport});
   await page.setContent(fs.readFileSync(path.join(root,'web/index.html'),'utf8').replace(/<script\b[^>]*>[\s\S]*?<\/script>/gi,'').replace(/<link\b[^>]*>/gi,''));
   for(const file of ['style.css','match-hud.css'])await page.addStyleTag({content:fs.readFileSync(path.join(root,'web',file),'utf8').replace('/match-font.ttf','data:font/ttf;base64,'+font)});
   await page.evaluate(()=>document.fonts.load('24px CupMatch'));
   await page.evaluate(()=>{window.whugaKeys={label:x=>x==='jump'?'空格':x==='crouch'?'C':x};window.WhugaReticleHud={heatColor:()=> '#fff'};document.getElementById('lobby').hidden=true;document.getElementById('match').hidden=false;});
   await page.addScriptTag({path:path.join(root,'web/match-hud.js')});
   for(const record of records){
    const s=record.state||record;
    const value=await page.evaluate(s=>{
     window.matchHud.reset();
     const p=s.players.find(q=>q.slot===s.me),other=s.players.find(q=>q.team!==p.team)||s.players.find(q=>q.slot!==p.slot);
     const args={state:s,player:p,other,others:[],view:null,offline:false,peerVisible:false,peerLarge:false,info:{},hint:'',flash:false,narrowMain:false};
     window.matchHud.update(args);
     const el=id=>document.getElementById(id),rect=e=>{const r=e.getBoundingClientRect();return {left:r.left,right:r.right,top:r.top,bottom:r.bottom};};
     const overlap=(a,b)=>Math.min(a.right,b.right)>Math.max(a.left,b.left)+.5&&Math.min(a.bottom,b.bottom)>Math.max(a.top,b.top)+.5;
     const collisions=[];
     for(const side of ['red','blue']){
      const meter=el(side+'-team').querySelector('.score-ribbon');
      if(meter){
       const label=meter.querySelector('span'),hp=meter.querySelector('strong'),context=meter.querySelector('.control-context');
       if(overlap(rect(label),rect(hp)))collisions.push(side+' label/value');
       if(context&&(overlap(rect(label),rect(context))||overlap(rect(hp),rect(context))))collisions.push(side+' trend/value');
      }
      if(rect(el(side+'-zones')).bottom>innerHeight*.17)collisions.push(side+' header overlaps play area');
     }
     const own=document.querySelectorAll('.roster .own-seat').length;
     const hpCount=s.mode==='league'?document.querySelectorAll('.roster-rail').length:null;
     const identity=el('identity').textContent;
     const clock=el('clock').textContent;
     window.matchHud.update({...args,offline:true});
     const stale={clock:el('clock').textContent,control:el('red-control').textContent,important:el('important-message').textContent,damage:Number(el('damage').style.opacity)};
     window.matchHud.update(args);
     return {mode:s.mode,own,hpCount,identity,clock,stale,collisions};
    },s);
    assert.deepEqual(value.collisions,[],JSON.stringify({viewport,value}));
    assert.equal(value.own,1);assert.match(value.identity,/我/);
    if(s.mode==='league')assert.equal(value.hpCount,6);
    assert.deepEqual(value.stale,{clock:'--:--',control:'等待',important:'',damage:0});
    results.push({viewport,...value});
    await page.screenshot({path:path.join(out,`${viewport.width}-${s.mode}-${s.me}.png`)});
   }
   await page.close();
  }
 }finally{await browser.close();}
 fs.writeFileSync(path.join(out,'hud-result.json'),JSON.stringify({passed:true,source:input,scope:'host-state HUD replay; not native F11; no emissions',results},null,2)+'\n');
 console.log(JSON.stringify({passed:true,samples:results.length,scope:'host-state HUD replay; not native F11'}));
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
