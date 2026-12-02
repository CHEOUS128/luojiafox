'use strict';
// Normal room smoke, with two local browser seats. This is not a two-computer
// Wi-Fi test and its render samples are not a performance benchmark claim.
const {chromium}=require('playwright');
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const url=process.argv[2]||'http://127.0.0.1:47861';
const output=path.resolve(process.argv[3]||'building-browser-smoke');
fs.mkdirSync(output,{recursive:true});
(async()=>{
  // The host parses the external scene before opening its listening socket.
  const readyDeadline=Date.now()+30000;let ready=false;
  while(Date.now()<readyDeadline){
    try { if((await fetch(url+'/api/info')).ok){ready=true;break;} } catch {}
    await new Promise(resolve=>setTimeout(resolve,200));
  }
  assert.ok(ready,'Normal room did not become ready within 30 seconds');
  const browser=await chromium.launch({channel:'msedge',headless:true});
  const page=await browser.newPage({viewport:{width:1600,height:900}}),errors=[];
  page.on('pageerror',e=>errors.push(String(e)));
  let latest=null;page.on('response',async r=>{if(r.url().includes('/api/state?'))try{latest=await r.json();}catch{}});
  try{
    await page.goto(url,{waitUntil:'domcontentloaded'});
    await page.waitForFunction(()=>window.whugaArena?.info,{timeout:120000});
    await page.locator('#team-select').selectOption('0');
    await page.locator('#role-select').selectOption('3');
    await page.locator('#join').click();
    await page.locator('#match').waitFor({state:'visible'});
    const join=await page.request.post(url+'/api/join',{data:{role:3,team:1}});
    assert.equal(join.status(),200);const second=await join.json();
    await page.waitForFunction(()=>document.getElementById('clock')?.textContent!=='--:--');
    await page.waitForTimeout(2000);
    // Exercise the existing normal-page worker path in the packaged runtime.
    // Empty visual observations are valid here; this does not score aim accuracy.
    const aimReady=page.waitForResponse(r=>r.url().endsWith('/api/aim/game'),{timeout:30000});
    await page.keyboard.press('r');
    const aimResponse=await aimReady,aimOutput=await aimResponse.json();
    assert.equal(aimResponse.status(),200);
    assert.equal(typeof aimOutput.valid,'boolean');
    assert.equal(typeof aimOutput.status,'string');
    assert.ok(!aimOutput.error,'Existing worker must start and accept the normal observation protocol');
    await page.keyboard.press('r');
    const frames=await page.evaluate(async()=>{
      const original=window.whugaArena.draw,samples=[];
      window.whugaArena.draw=function(...args){const start=performance.now();try{return original.apply(this,args);}finally{samples.push(performance.now()-start);}};
      const start=performance.now();await new Promise(r=>setTimeout(r,3000));
      window.whugaArena.draw=original;return {elapsedMs:performance.now()-start,drawCalls:samples.length,drawMs:samples};
    });
    await page.screenshot({path:path.join(output,'normal-room-1600x900.png')});
    assert.ok(latest,'state received');assert.equal(latest.mode,'outpost');assert.equal(latest.players.length,2);
    const report={kind:'normal-exe-local-room-smoke',url,viewport:[1600,900],errors,
      phase:latest.phase,tick:latest.tick,structures:latest.structures,logistics:latest.logistics,renderSample:frames,
      arenaInfo:await page.evaluate(()=>window.whugaArena.info),
      existingWorker:{normalPageRequest:true,status:aimOutput.status,valid:aimOutput.valid},
      note:'Two local seats; rendered game state. No hit-rate or cross-computer claim.'};
    fs.writeFileSync(path.join(output,'browser-report.json'),JSON.stringify(report,null,2));
    await page.request.post(url+'/api/leave',{data:{token:second.token}});
    assert.deepEqual(errors,[]);
    console.log(JSON.stringify({passed:true,phase:report.phase,buildings:report.structures.length,drawCalls:frames.drawCalls,output}));
  }finally{await browser.close();}
})().catch(error=>{console.error(error);process.exitCode=1;});
