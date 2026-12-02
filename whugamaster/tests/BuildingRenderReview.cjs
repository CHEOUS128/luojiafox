'use strict';
// Developer visual inspection. Fixture state/camera placement is explicit;
// screenshots are not live-match measurements and never calibrate auto-aim.
const http=require('node:http'),fs=require('node:fs'),path=require('node:path');
const {chromium}=require('playwright'),assert=require('node:assert/strict');
const host=process.argv[2]||'http://127.0.0.1:47862',fixtures=path.resolve(process.argv[3]||'.'),out=path.resolve(process.argv[4]||'building-render-review');
fs.mkdirSync(out,{recursive:true});
const files=fs.readdirSync(fixtures).filter(n=>n.endsWith('.json'));
assert.ok(files.length,'Expected explicitly constructed JSON snapshot files');
const html=`<!doctype html><meta charset="utf-8"><title>建筑规则画面检查</title><style>body{margin:0;background:#172127;color:white;font:18px sans-serif}canvas{display:block;width:1440px;height:900px}p{position:absolute;left:20px;top:10px;background:#172127d9;padding:12px;pointer-events:none}</style><canvas id="view"></canvas><p id="label"></p><script src="/venue-hall.js"></script><script src="/arena-render.js"></script>`;
const server=http.createServer(async(req,res)=>{try{
  if(req.url==='/'){res.setHeader('Content-Type','text/html;charset=utf-8');res.end(html);return;}
  const url=new URL(req.url,'http://localhost');
  const allowed=['/venue-hall.js','/arena-render.js','/bodies.json','/building-assets.json','/arena/light.mesh'];
  if(!allowed.includes(url.pathname)){res.writeHead(404);res.end();return;}
  const remote=await fetch(host+url.pathname);res.writeHead(remote.status,{'Content-Type':remote.headers.get('content-type')||'application/octet-stream'});res.end(Buffer.from(await remote.arrayBuffer()));
}catch(e){res.writeHead(500);res.end(String(e));}});
(async()=>{
  await new Promise(r=>server.listen(0,'127.0.0.1',r));
  const browser=await chromium.launch({channel:'msedge',headless:true}),page=await browser.newPage({viewport:{width:1440,height:900}}),errors=[],results=[];
  page.on('pageerror',e=>errors.push(String(e)));
  try{
    await page.goto('http://127.0.0.1:'+server.address().port);
    await page.evaluate(()=>window.whugaArena.load(false));
    for(const name of files){
      const raw=JSON.parse(fs.readFileSync(path.join(fixtures,name),'utf8')),state=raw.state||raw;
      if(!state.players||!state.structures)continue;
      for(const kind of ['base','outpost']){
        const result=await page.evaluate(({state,kind,name})=>{
          const s=structuredClone(state),b=s.structures.find(b=>b.kind===kind&&b.home===0),catalog=window.whugaArena.buildingAssets;
          if(!b)throw Error('Missing '+kind);
          // Known scene coordinates are used solely to position this inspection camera.
          const center=kind==='base'?[-11.5855,1.05,0]:[-3.024,1.0,3.9],eye=[center[0]+2.4,center[1]+.55,center[2]+2.1];
          const me=s.players.find(p=>p.slot===s.me)||s.players[0];s.me=me.slot;s.players=[me];me.online=true;me.hp=Math.max(1,me.hp);
          me.x=50+eye[0]/.28;me.y=eye[1]-(me.eyeHeight||.56);me.z=30+eye[2]/(16/60);
          const yaw=Math.atan2(center[2]-eye[2],center[0]-eye[0]),pitch=Math.atan2(center[1]-eye[1],Math.hypot(center[0]-eye[0],center[2]-eye[2]))+5*Math.PI/180;
          window.whugaArena.draw(document.getElementById('view'),s,me.slot,yaw,1440,false,pitch);
          const obs=window.whugaArena.observeMain(document.getElementById('view'),s,yaw,pitch,false);
          window.whugaArena.draw(document.getElementById('view'),s,me.slot,yaw,1440,false,pitch);
          document.getElementById('label').textContent='开发检查画面 · '+name+' · '+kind+'（构造状态，不是实战成绩）';
          return {kind,name,building:b,normalVehicleObservationCount:obs?.armors?.length??null,camera:{eye,yaw,pitch}};
        },{state,kind,name});
        assert.equal(result.normalVehicleObservationCount,0,'Normal vehicle observation must not target buildings');
        await page.screenshot({path:path.join(out,name.replace('.json','')+'-'+kind+'.png')});results.push(result);
      }
    }
    assert.ok(results.length);assert.deepEqual(errors,[]);
    fs.writeFileSync(path.join(out,'render-review.json'),JSON.stringify({fixtureOnly:true,results,errors},null,2));
    console.log(JSON.stringify({passed:true,views:results.length,normalRBuildings:0,out}));
  }finally{await browser.close();await new Promise(r=>server.close(r));}
})().catch(e=>{console.error(e);server.close();process.exitCode=1;});
