'use strict';
// Run against an otherwise empty normal room, e.g. --mode league --seats 6.
// Local browser seats + API enemy seats; not a multi-computer WiFi claim.
const {chromium}=require('playwright');
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const url=process.argv[2]||'http://127.0.0.1:47862';
const output=path.resolve(process.argv[3]||path.join(require('node:os').tmpdir(),'whuga-ping-browser-sync'));
const ownTeam=Number(process.argv[4]||0);
assert.ok(ownTeam===0||ownTeam===1,'team argument is 0 (red) or 1 (blue)');
fs.mkdirSync(output,{recursive:true});
const trace=[],apiSeats=[],pageTokens=[],pages=[],errors=[];
let browser,keepalive;
async function api(route,data){
  const response=await fetch(url+'/api/'+route,data?{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(data)}:{});
  const body=await response.json();return {status:response.status,body};
}
async function state(token){const result=await api('state?token='+encodeURIComponent(token));assert.equal(result.status,200);return result.body;}
const delay=ms=>new Promise(r=>setTimeout(r,ms));
async function until(fn,label,timeout=8000){const start=Date.now();while(Date.now()-start<timeout){if(await fn())return;await delay(80);}throw new Error('Timeout: '+label);}
async function addPage(){
  const page=await browser.newPage({viewport:{width:1600,height:900}});pages.push(page);
  page.on('pageerror',e=>errors.push(String(e)));
  await page.goto(url,{waitUntil:'domcontentloaded'});
  await page.waitForFunction(()=>!document.getElementById('join').disabled,{timeout:120000});
  await page.locator('#team-select').selectOption(String(ownTeam));await page.locator('#role-select').selectOption('0');
  const joined=page.waitForResponse(r=>r.url().endsWith('/api/join')&&r.request().method()==='POST');
  await page.locator('#join').click();const reply=await (await joined).json();
  assert.ok(reply.token);pageTokens.push(reply.token);await page.locator('#match').waitFor({state:'visible'});
  return {page,token:reply.token};
}
(async()=>{
  const info=(await api('info')).body,teamSize=info.room.seats/2;
  assert.ok(teamSize>=2,'need at least two teammates (league/6 or outpost/4)');
  browser=await chromium.launch({channel:'msedge',headless:true});
  const red=[];for(let i=0;i<teamSize;i++)red.push(await addPage());
  for(let i=0;i<teamSize;i++){
    const join=await api('join',{team:1-ownTeam,role:0});assert.equal(join.status,200);apiSeats.push(join.body.token);
  }
  keepalive=setInterval(()=>{for(const t of apiSeats)void api('state?token='+t);},700);
  const sender=red[0],mates=red.slice(1);
  await until(async()=>(await state(sender.token)).phase==='playing','match start');
  await sender.page.keyboard.press('m');await sender.page.locator('#large-map').waitFor({state:'visible'});
  if(ownTeam===1){
    await sender.page.locator('#large-map').hover();await sender.page.mouse.wheel(0,-240);await delay(200);
    assert.ok(await sender.page.evaluate(()=>window.whugaSeats.camera.zoom>1));
    trace.push({test:'blue-map-zoom',zoom:await sender.page.evaluate(()=>window.whugaSeats.camera.zoom)});
  }
  async function place(rx,ry){
    await sender.page.locator('#ping-place').click();
    const box=await sender.page.locator('#large-map').boundingBox();
    const click={clientX:box.x+box.width*rx,clientY:box.y+box.height*ry};
    const expected=await sender.page.evaluate(({click,ownTeam})=>{
      const rect=window.fieldPings.mapRect(document.getElementById('large-map'));
      const p=window.whugaSeats.mapInput(click.clientX,click.clientY,rect);
      let u=(p.clientX-rect.left)/rect.width,v=(p.clientY-rect.top)/rect.height;
      if(ownTeam===1){u=1-u;v=1-v;}return {x:u*100,z:v*60};
    },{click,ownTeam});
    await sender.page.mouse.click(click.clientX,click.clientY);
    await until(async()=>(await state(sender.token)).teamPings.marks.length===1,'place mark');
    const placed=(await state(sender.token)).teamPings.marks[0];
    assert.ok(Math.abs(placed.x-expected.x)<.1&&Math.abs(placed.z-expected.z)<.1,'actual click reaches the intended host world point');
    return placed;
  }
  let mark=await place(.56,.4);const senderState=await state(sender.token),slot=senderState.me;
  const mateSlots=await Promise.all(mates.map(async m=>(await state(m.token)).me));
  // Teammates do not have to open the full map: the currently visible minimap is sufficient.
  await until(async()=>{const current=(await state(sender.token)).teamPings.marks[0];return current&&mateSlots.every(s=>current.displayed.includes(s));},'actual teammate display receipts');
  mark=(await state(sender.token)).teamPings.marks[0];assert.deepEqual(mark.received,[]);
  trace.push({test:'rendered-not-human',mark});
  await mates[0].page.keyboard.press('m');
  await mates[0].page.locator('#ping-responses button').filter({hasText:'收到'}).click();
  await until(async()=>(await state(sender.token)).teamPings.marks[0].received.includes(mateSlots[0]),'manual human acknowledgement');
  assert.equal((await state(sender.token)).teamPings.marks[0].received.length,1);
  await until(async()=>/已收到/.test(await sender.page.locator('#ping-responses').innerText()),'sender shows human receipt');
  const feedback=await sender.page.locator('#ping-responses').innerText();
  if(mates.length>1)assert.match(feedback,/已显示/);
  trace.push({test:'per-seat-feedback',feedback});
  const enemy=apiSeats[0];assert.deepEqual((await state(enemy)).teamPings.marks,[]);
  for(const action of ['ack','display','withdraw']){
    const rejected=await api('ping',{token:enemy,round:senderState.round,seq:1,action,slot,id:mark.id});
    assert.notEqual(rejected.status,200);trace.push({test:'enemy-'+action,status:rejected.status});
  }
  const beforeReload=mateSlots[0];await mates[0].page.reload({waitUntil:'domcontentloaded'});
  await mates[0].page.locator('#match').waitFor({state:'visible',timeout:120000});
  assert.equal((await state(mates[0].token)).me,beforeReload);trace.push({test:'same-token-reload',slot:beforeReload});
  const oldId=mark.id;await sender.page.locator('#ping-place').click();
  const box=await sender.page.locator('#large-map').boundingBox();await sender.page.mouse.click(box.x+box.width*.62,box.y+box.height*.35);
  await until(async()=>{const m=(await state(sender.token)).teamPings.marks[0];return m&&m.id!==oldId;},'replacement');
  mark=(await state(sender.token)).teamPings.marks[0];assert.deepEqual(mark.received,[]);
  trace.push({test:'replace-new-id-clears-human-receipt',mark});
  await until(async()=>/撤回我的点/.test(await sender.page.locator('#ping-responses').innerText()),'withdraw button');
  await sender.page.locator('#ping-responses button').filter({hasText:'撤回'}).click();
  await until(async()=>(await state(sender.token)).teamPings.marks.length===0,'withdraw removes mark');
  trace.push({test:'withdraw'});
  await place(.53,.4);await delay(12300);
  assert.deepEqual((await state(sender.token)).teamPings.marks,[]);trace.push({test:'12-second-expiry'});
  await place(.53,.4);
  const oldRound=(await state(sender.token)).round;
  await api('leave',{token:apiSeats[0]});apiSeats.shift();
  assert.deepEqual((await state(sender.token)).teamPings.marks,[]);
  const rejoin=await api('join',{team:1-ownTeam,role:0});assert.equal(rejoin.status,200);apiSeats.push(rejoin.body.token);
  await until(async()=>(await state(sender.token)).round>oldRound,'new round');
  const after=(await state(sender.token));assert.deepEqual(after.teamPings.marks,[]);assert.equal(after.teamPings.seq,0);
  trace.push({test:'new-round-clear',round:after.round,seq:after.teamPings.seq});
  for(const team of [0,1]){
    const back=await sender.page.evaluate(team=>{const p=window.fieldPings,w={width:100,depth:60},uv=p.project({x:24,z:43},w,team);return p.unproject(uv.u*400,uv.v*240,{left:0,top:0,width:400,height:240},w,team);},team);
    assert.ok(Math.abs(back.x-24)<1e-9&&Math.abs(back.z-43)<1e-9);
  }
  assert.deepEqual(errors,[]);trace.push({test:'red-blue-map-coordinate-roundtrip'});
  await sender.page.screenshot({path:path.join(output,'ping-ui.png')});
  const report={passed:true,url,mode:info.mode,seats:info.room.seats,team:ownTeam,actualBrowserTeammates:red.length,apiEnemySeats:apiSeats.length,trace,errors,note:'Same-computer normal EXE browsers; no F11 or multi-PC WiFi claim.'};
  fs.writeFileSync(path.join(output,'ping-browser-report.json'),JSON.stringify(report,null,2));console.log(JSON.stringify(report));
})().catch(async error=>{
  const debug=[];
  for(let i=0;i<pages.length;i++)try{
    await pages[i].screenshot({path:path.join(output,'failure-seat-'+i+'.png')});
    const snapshot=pageTokens[i]?await state(pageTokens[i]):null;
    debug.push({state:snapshot,ui:await pages[i].evaluate(()=>{
      const node=document.getElementById('mini'),rect=window.fieldPings.mapRect(node),saved=JSON.parse(sessionStorage.getItem('whugamaster.room.seat.v1')||'null');
      return {hidden:document.hidden,rect,miniElement:document.elementFromPoint(rect.left+rect.width*.56,rect.top+rect.height*.4)?.id,saved,toast:document.getElementById('ping-toast').textContent};
    })});
  }catch{}
  fs.writeFileSync(path.join(output,'ping-browser-error.json'),JSON.stringify({error:String(error),trace,errors,debug},null,2));console.error(error);process.exitCode=1;
})
  .finally(async()=>{clearInterval(keepalive);if(browser)await browser.close();for(const token of [...pageTokens,...apiSeats])try{await api('leave',{token});}catch{}});
