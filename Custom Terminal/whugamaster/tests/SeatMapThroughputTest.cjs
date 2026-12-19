'use strict';
// Compare the frozen pre-sync UI and the synchronized UI on the same real host/terrain.
// Counts calls submitted to the local renderer, not unique pixels/decoder frames or native F11.
const {chromium}=require('playwright');
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),{execFileSync}=require('node:child_process'),assert=require('node:assert/strict');
const room=new URL(process.argv[2]||'http://127.0.0.1:47863'),out=path.resolve(process.argv[3]||path.join(os.tmpdir(),'whuga-peer-throughput'));
if(!['127.0.0.1','localhost','[::1]'].includes(room.hostname))throw Error('Use an isolated localhost outpost room.');
const sourceOverlay=process.argv.includes('--source-ui');
const reverse=process.argv.includes('--reverse');
const baselineRef='bc94ad3c6bd5036dab0267da71113b7d5a4b2547';
const root=path.resolve(__dirname,'..'),legacyAssets=['index.html','style.css','game.js','match-hud.js','field-pings.js'];
fs.mkdirSync(out,{recursive:true});
(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true}),results=[];
  try{for(const variant of (reverse?['synchronized','HEAD-before-sync']:['HEAD-before-sync','synchronized'])){
    const page=await browser.newPage({viewport:{width:1920,height:1080}}),tokens=[],errors=[];let timer,ownToken;
    const post=async(endpoint,data)=>{const r=await page.request.post(new URL('/api/'+endpoint,room).href,{data});assert(r.ok(),await r.text());return r.json();};
    page.on('pageerror',e=>errors.push(String(e)));
    try{
      if(variant==='HEAD-before-sync')for(const asset of legacyAssets){
        const body=execFileSync('git',['show',baselineRef+':whugamaster/web/'+asset],{cwd:root});
        await page.route('**/'+(asset==='index.html'?'':asset),r=>r.fulfill({body,contentType:asset.endsWith('.html')?'text/html':asset.endsWith('.css')?'text/css':'application/javascript'}));
      }
      if(variant==='synchronized'&&sourceOverlay)for(const asset of ['seat-map.js','seat-map.css'])await page.route('**/'+asset,r=>r.fulfill({path:path.join(root,'web',asset),contentType:asset.endsWith('.css')?'text/css':'application/javascript'}));
      await page.goto(room.href,{waitUntil:'domcontentloaded'});await page.waitForFunction(()=>window.whugaArena?.info,{timeout:120000});
      await page.locator('#team-select').selectOption('0');await page.locator('#role-select').selectOption('3');await page.locator('#join').click();
      await page.locator('#match').waitFor({state:'visible'});
      ownToken=await page.evaluate(()=>JSON.parse(sessionStorage.getItem('whugamaster.room.seat.v1')).token);
      const info=await(await page.request.get(new URL('/api/info',room).href)).json(),roles=[3,4,1,7].slice(0,info.room.seats/2);
      for(const team of [0,1])for(const role of roles)if(!(team===0&&role===3))tokens.push((await post('join',{team,role})).token);
      timer=setInterval(()=>{for(const token of tokens)void page.request.get(new URL('/api/state?token='+encodeURIComponent(token),room).href).catch(()=>{});},1000);
      await page.waitForFunction(()=>document.querySelector('#stage').textContent.includes('比赛中'));
      await page.keyboard.press('m');await page.locator('#map-layer').waitFor({state:'visible'});await page.waitForTimeout(3000);
      const sample=await page.evaluate(async()=>{
        const start=performance.now(),end=start+30000,records={},draw=window.whugaArena.draw;
        window.whugaArena.draw=function(canvas,...rest){
          const t=performance.now(),slot=canvas.dataset.peerSlot;
          const result=draw.call(this,canvas,...rest);
          if(slot!==undefined){const p=records[slot]||(records[slot]={drawCalls:0,last:start,maxGapMs:0,totalDrawMs:0});p.drawCalls++;p.maxGapMs=Math.max(p.maxGapMs,t-p.last);p.last=t;p.totalDrawMs+=performance.now()-t;}
          return result;
        };
        await new Promise(r=>setTimeout(r,30000));const finish=performance.now();window.whugaArena.draw=draw;
        for(const p of Object.values(records)){p.maxGapMs=Math.max(p.maxGapMs,finish-p.last);delete p.last;p.meanDrawMs=p.totalDrawMs/p.drawCalls;}
        return {elapsedMs:finish-start,records};
      });
      assert(Object.keys(sample.records).length===roles.length-1,'every teammate must produce actual draw calls');assert.deepEqual(errors,[]);
      results.push({variant,mode:'outpost',seats:info.room.seats,view:'M map; no enlargement; zoom 1x',sourceOverlay:variant==='synchronized'&&sourceOverlay,...sample,errors});
      console.log(JSON.stringify(results.at(-1)));
    }finally{clearInterval(timer);for(const token of [...tokens,ownToken].filter(Boolean))try{await post('leave',{token});}catch{}await page.close();}
  }}finally{await browser.close();}
  const before=results.find(r=>r.variant==='HEAD-before-sync'),after=results.find(r=>r.variant==='synchronized'),comparison=Object.entries(after.records).map(([slot,p])=>({slot,oldDrawCalls:before.records[slot].drawCalls,newDrawCalls:p.drawCalls,retainedRatio:p.drawCalls/before.records[slot].drawCalls,oldMaxGapMs:before.records[slot].maxGapMs,newMaxGapMs:p.maxGapMs}));
  const report={kind:'same-host-local-game-render-submission-throughput',baselineRef,nativeF11:false,secondsPerVariant:30,comparison,target95Percent:comparison.every(p=>p.retainedRatio>=.95),results,note:'Counts local whugaArena.draw calls only. The renderer can return a cached signature without changing pixels, so these are not unique new image frames or decoder frames. No cross-machine video transport claim. Sequential timing is subject to machine load.'};
  fs.writeFileSync(path.join(out,'peer-throughput-report.json'),JSON.stringify(report,null,2));console.log(JSON.stringify({target95Percent:report.target95Percent,comparison}));
})().catch(e=>{console.error(e);process.exitCode=1;});
