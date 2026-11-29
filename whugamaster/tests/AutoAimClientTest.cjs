'use strict';
// No browser, live room, model or hardware is used. Only the async game transport runs.
const assert=require('node:assert/strict');
const WhugaAutoAimClient=require('../web/autoaim-client.js');
const flush=async()=>{for(let i=0;i<12;i++)await Promise.resolve();};
const observation=time=>({time,camera:{width:640,height:360,fx:300,fy:300,cx:319.5,cy:179.5},yaw:0,pitch:0,
  observer:{position:[1,.48,2],hiddenTarget:[99,99,99]},armors:[{points:[[1,1],[4,1],[4,5],[1,5]],
    color:'blue',number:3,type:'small',width:.2,height:.1,worldPosition:[99,99,99],id:77}],
  diagnostics:{hiddenTarget:[99,99,99]},targetVelocity:[1,2,3]});
function fixture(options={}) {
  let now=1000,serial=0,timerId=0,current=true;
  const requests=[],closes=[],results=[],statuses=[],timers=new Map();
  const fetch=(url,init)=>{
    const body=JSON.parse(init.body);
    if(url==='/api/aim/close'){assert.equal(body.game,true);closes.push(body.session);return Promise.resolve({ok:true,json:async()=>({closed:true})});}
    assert.equal(url,'/api/aim/game');
    return new Promise((resolve,reject)=>requests.push({body,init,resolve,reject}));
  };
  const client=new WhugaAutoAimClient({fetch,clock:()=>now,makeSession:()=>(++serial).toString(16).padStart(32,'0'),
    setTimeout:(fn,ms)=>{const id=++timerId;timers.set(id,{fn,due:now+ms});return id;},clearTimeout:id=>timers.delete(id),
    onResult:(out,meta)=>results.push({out,meta}),onStatus:s=>statuses.push(s),...options});
  function frame(time,extra={}){return {observation:observation(time),token:'seat-one',round:1,lifeId:2,
    viewKey:'wide:640x360',isCurrent:()=>current,now,...extra};}
  function finish(index,extra={},ok=true) {
    const request=requests[index],input=request.body.observation;
    request.resolve({ok,json:async()=>({seq:input.seq,time:input.time,status:'tracking',valid:true,yaw:.3,pitch:.1,...extra})});
  }
  function advance(ms){now+=ms;for(const [id,timer] of [...timers])if(timer.due<=now){timers.delete(id);timer.fn();}}
  return {client,frame,finish,advance,requests,closes,results,statuses,timers,setCurrent:value=>{current=value;}};
}

async function main() {
  {
    const f=fixture(),pending=f.client.step(f.frame(.1));
    f.finish(0,{error:'观测已经过期，请重新获取。',code:'stale_observation'},false);
    assert.equal(await pending,null);await flush();
    assert.equal(f.client.state.status,'stale','expired snapshots wait for the next frame');
    assert.equal(f.closes.length,0,'temporary expiration does not close the enabled assist');
    const retry=f.client.step(f.frame(.2));
    assert.equal(f.requests[1].body.observation.reset,true);
    f.finish(1);assert.ok(await retry);assert.equal(f.results.length,1);f.client.close();
  }
  {
    const f=fixture(),input=f.frame(.1),pending=f.client.step(input);
    assert.equal(f.requests.length,1,'observation POST starts before the caller can render the rest of a frame');
    await flush();
    assert.equal(f.requests.length,1);assert.equal(f.client.busy,true);
    const sent=f.requests[0].body;
    assert.deepEqual(Object.keys(sent).sort(),['lifeId','observation','round','token']);
    assert.deepEqual(Object.keys(sent.observation).sort(),['armors','camera','pitch','reset','schema','seq','session','time','yaw']);
    assert.equal('observer' in sent.observation,false,'engine self position is outside the competition input boundary');
    assert.equal('worldPosition' in sent.observation.armors[0],false);assert.equal('id' in sent.observation.armors[0],false);
    assert.equal(sent.observation.reset,true);
    input.observation.armors[0].points[0][0]=99;
    assert.equal(sent.observation.armors[0].points[0][0],1);
    assert.equal(await f.client.step(f.frame(.2)),null);assert.equal(f.requests.length,1);
    f.advance(40);f.finish(0);assert.ok(await pending);await flush();
    assert.equal(f.client.busy,false);assert.equal(f.results.length,1);assert.equal(f.results[0].meta.ageMs,40);
    assert.deepEqual(f.results[0].meta.context,{token:'seat-one',round:1,lifeId:2,viewKey:'wide:640x360'});
    assert.equal(f.client.state.status,'tracking');
    assert.equal(await f.client.step(f.frame(.1)),null);assert.equal(await f.client.step(f.frame(.05)),null);
    assert.equal(f.requests.length,1);
    const next=f.client.step(f.frame(.2));await flush();assert.equal(f.requests[1].body.observation.reset,false);
    assert.equal(f.requests[1].body.observation.session,sent.observation.session);
    f.finish(1,{valid:false,status:'lost'});assert.equal((await next).valid,false);assert.equal(f.results.length,2);
    assert.equal(f.client.state.status,'lost');f.client.close();await flush();
  }
  {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();
    const oldSession=f.requests[0].body.observation.session;f.client.suspend();
    assert.equal(f.requests[0].init.signal.aborted,false,'suspend lets the old POST settle');
    assert.ok(f.closes.includes(oldSession));assert.equal(await f.client.step(f.frame(.2)),null);
    f.finish(0);assert.equal(await pending,null);await flush();assert.equal(f.results.length,0);
    assert.ok(f.closes.filter(s=>s===oldSession).length>=2,'close again after a possibly late worker creation');
    const next=f.client.step(f.frame(.2));await flush();
    assert.notEqual(f.requests[1].body.observation.session,oldSession);assert.equal(f.requests[1].body.observation.reset,true);
    f.finish(1);assert.ok(await next);assert.equal(f.results.length,1);f.client.close();
  }
  for(const changed of [{token:'seat-two'},{round:2},{lifeId:3},{viewKey:'narrow:1280x720'}]) {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();
    assert.equal(await f.client.step(f.frame(.1,changed)),null);
    f.finish(0);assert.equal(await pending,null);await flush();assert.equal(f.results.length,0);
    const next=f.client.step(f.frame(.1,changed));await flush();
    assert.equal(f.requests[1].body.observation.reset,true);f.finish(1);assert.ok(await next);f.client.close();
  }
  {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();f.setCurrent(false);f.finish(0);
    assert.equal(await pending,null);assert.equal(f.results.length,0);assert.equal(f.client.state.status,'suspended');
    f.client.close();
  }
  {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();f.advance(151);f.finish(0);
    assert.equal(await pending,null);assert.equal(f.results.length,0);assert.equal(f.client.state.status,'stale');
    const next=f.client.step(f.frame(.2));await flush();f.finish(1);assert.ok(await next);f.client.close();
  }
  {
    const f=fixture(),old=f.frame(.1);f.advance(151);
    assert.equal(await f.client.step(old),null);assert.equal(f.requests.length,0);assert.equal(f.client.state.status,'stale');
    f.client.close();
  }
  for(const invalid of [{seq:999},{time:999},{valid:true,yaw:NaN},{valid:'true'},{status:null}]) {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();f.finish(0,invalid);
    assert.equal(await pending,null);assert.equal(f.results.length,0);assert.equal(f.client.state.status,'error');
    assert.ok(f.closes.length>0);f.client.close();
  }
  {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();f.finish(0,{error:'游戏算法组件缺失'},false);
    assert.equal(await pending,null);assert.equal(f.client.state.message,'游戏算法组件缺失');assert.equal(f.results.length,0);
    assert.equal(f.client.state.status,'error');f.client.close();
  }
  {
    const f=fixture({timeoutMs:500}),pending=f.client.step(f.frame(.1));await flush();f.advance(501);
    assert.equal(await pending,null);assert.equal(f.client.state.status,'error');assert.match(f.client.state.message,/超时/);
    assert.equal(f.requests[0].init.signal.aborted,true);
    assert.equal(f.client.busy,true,'a mock ignoring abort still counts as an in-flight request');
    assert.equal(await f.client.step(f.frame(.2)),null);f.finish(0);await flush();
    assert.equal(f.client.busy,false);assert.equal(f.results.length,0);
    assert.ok(f.closes.length>=2);f.client.close();
  }
  {
    const f=fixture(),pending=f.client.step(f.frame(.1));await flush();f.client.close();f.finish(0);
    assert.equal(await pending,null);await flush();assert.equal(f.results.length,0);assert.equal(f.client.closed,true);
    assert.equal(await f.client.step(f.frame(.2)),null);assert.equal(f.requests.length,1);
  }
  {
    const f=fixture(),bad=f.frame(.1);bad.observation.pitch=NaN;
    assert.equal(await f.client.step(bad),null);assert.equal(f.requests.length,0);assert.equal(f.client.state.status,'error');
    f.client.close();
  }
  {
    const f=fixture(),frame=f.frame(.1);
    frame.observation.observer.position=[NaN,999999,-999999];
    const pending=f.client.step(frame);
    assert.equal('observer' in f.requests[0].body.observation,false,'even malformed forbidden data is never read or serialized');
    f.finish(0);assert.ok(await pending);f.client.close();
  }
  {
    const f=fixture(),bad=f.frame(.1);bad.observation.armors[0].number={position:[99,99,99]};
    assert.equal(await f.client.step(bad),null);assert.equal(f.requests.length,0);assert.equal(f.client.state.status,'error');
    f.client.close();
  }
  {
    let f;f=fixture({onStatus:s=>{if(s.status==='tracking')f.client.suspend();}});
    const pending=f.client.step(f.frame(.1));await flush();f.finish(0);
    assert.equal(await pending,null);assert.equal(f.results.length,0,'status callbacks cannot revive a closed control context');
    f.client.close();
  }
  console.log('PASS AutoAimClient: whitelisted frame snapshots, single flight, timestamps, lifecycle isolation, stale/error handling and close races');
}
main().catch(error=>{console.error(error);process.exitCode=1;});
