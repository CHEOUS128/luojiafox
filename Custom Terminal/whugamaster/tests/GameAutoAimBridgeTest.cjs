'use strict';
// HTTP integration against a NEW, empty local duel/2 host. Never opens a browser.
// Start the next build separately with --serve --port 47928 --mode duel --seats 2.
// Usage: node tests/GameAutoAimBridgeTest.cjs http://127.0.0.1:47928
// This script joins/leaves its two seats and closes only its own random sessions.
const assert=require('node:assert/strict');
const {randomBytes}=require('node:crypto');
const fs=require('node:fs');
const path=require('node:path');
const {execFile}=require('node:child_process');
const {promisify}=require('node:util');
const execute=promisify(execFile);
const base=new URL(process.argv[2] || 'http://127.0.0.1:47928');
if(base.protocol!=='http:' || !['127.0.0.1','localhost','[::1]'].includes(base.hostname) ||
   !base.port || ['47826','47926'].includes(base.port) || base.pathname!=='/' ||
   base.username || base.password || base.search || base.hash)
  throw Error('Use a separate localhost test host, never ports 47826 or 47926.');

const sessions=new Set(),seats=new Set();
let runtime,calibrationFile;
const camera={width:960,height:540,fx:600,fy:600,cx:480,cy:270};
let checks=0,hostPid;
const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
function check(value,label){checks++;assert.ok(value,label);}
function same(value,expected,label){checks++;assert.deepEqual(value,expected,label);}
function near(value,expected,tolerance,label){check(Number.isFinite(value)&&Math.abs(value-expected)<=tolerance,`${label}: ${value} vs ${expected}`);}
function clone(value){return structuredClone(value);}
function newSession(){const session={id:randomBytes(16).toString('hex'),seq:0,time:-1};sessions.add(session.id);return session;}

async function request(endpoint,payload){
  const pathname=new URL(endpoint,base).pathname;
  check(['/api/info','/api/state','/api/join','/api/leave','/api/aim/status','/api/aim/game','/api/aim/step','/api/aim/close'].includes(pathname),
    'Only read-only room, seat lifecycle and game-aim endpoints are allowed');
  const response=await fetch(new URL(endpoint,base),{method:payload===undefined?'GET':'POST',
    headers:payload===undefined?undefined:{'Content-Type':'application/json'},
    body:payload===undefined?undefined:JSON.stringify(payload),redirect:'error',signal:AbortSignal.timeout(10000)});
  const text=await response.text();let body;
  try{body=JSON.parse(text);}catch{throw Error(`${pathname} returned non-JSON HTTP ${response.status}: ${text.slice(0,160)}`);}
  return {code:response.status,body};
}
async function success(endpoint,payload){
  const result=await request(endpoint,payload);
  same(result.code,200,`${endpoint}: HTTP 200, received ${JSON.stringify(result.body)}`);
  check(!result.body.error,`${endpoint}: no application error`);return result.body;
}
async function rejected(payload,code,label,endpoint='/api/aim/game'){
  const result=await request(endpoint,payload);
  same(result.code,code,`${label}: explicit rejection, received ${JSON.stringify(result.body)}`);
  check(typeof result.body.error==='string' && result.body.error.length>0,`${label}: clear error message`);
}
async function snapshot(token){return success('/api/state?token='+encodeURIComponent(token));}
async function join(role,team){
  const body=await success('/api/join',{role,team});
  check(typeof body.token==='string' && body.token.length>0,'New seat has a token');seats.add(body.token);return body.token;
}
async function leave(token){await success('/api/leave',{token});seats.delete(token);}
async function close(session){
  const result=await success('/api/aim/close',{session,game:true});same(result.closed,true,'Game session close acknowledged');sessions.delete(session);
}
function owner(state){const me=state.players.find(player=>player.slot===state.me);check(Boolean(me),'Snapshot identifies own seat');return me;}
function armor(team){
  // Independent upright virtual rectangle, four metres ahead of this fixture's
  // camera. No enemy position, velocity, identity or prediction is sent.
  const width=.247,height=.1736,depth=4;
  return {points:[[-1,-1],[1,-1],[1,1],[-1,1]].map(([u,v])=>[
    camera.cx+u*width*camera.fx/(2*depth),camera.cy+v*height*camera.fy/(2*depth)]),
    color:team===0?'blue':'red',number:3,type:'small',width,height};
}
async function packet(session,token,{visible=false,reset=false}={}){
  // Retain cleanup ownership even for a deliberately late request that should
  // be rejected after close. A regression must not leave an unexpected worker.
  sessions.add(session.id);
  let state=await snapshot(token),time=state.tick/state.simulation.tickHz;
  while(time<=session.time){await wait(20);state=await snapshot(token);time=state.tick/state.simulation.tickHz;}
  const me=owner(state);session.seq++;session.time=time;
  const payload={token,round:state.round,lifeId:me.lifeId,observation:{schema:'whuga-observation-v1',
    session:session.id,seq:session.seq,time,reset:reset||session.seq===1,camera:{...camera},
    yaw:0,pitch:0,armors:visible?[armor(me.team)]:[]}};
  same(Object.keys(payload).sort(),['token','round','lifeId','observation'].sort(),'Request contains identity and observations only');
  same(Object.keys(payload.observation).sort(),['schema','session','seq','time','reset','camera','yaw','pitch','armors'].sort(),
    'Public flight configuration is never supplied by the client');
  return {payload,state};
}
function echo(body,packet){
  same(body.seq,packet.observation.seq,'Worker echoes this frame sequence');near(body.time,packet.observation.time,1e-9,'Worker echoes observation time');
  same(typeof body.valid,'boolean','Explicit validity');
  check(!Object.hasOwn(body,'fire')&&!Object.hasOwn(body,'shoot'),'Response contains no firing action');
}

async function powershell(script){
  const {stdout}=await execute('powershell.exe',['-NoLogo','-NoProfile','-NonInteractive','-Command',
    '[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false); '+script],
    {encoding:'utf8',windowsHide:true,timeout:10000,maxBuffer:1024*1024});
  return stdout.trim()?JSON.parse(stdout):null;
}
async function identifyHost(){
  same(process.platform,'win32','Local process reclamation check runs on Windows');
  const found=await powershell(`@(Get-NetTCPConnection -State Listen -LocalPort ${Number(base.port)} | Select-Object -ExpandProperty OwningProcess -Unique) | ConvertTo-Json -Compress`);
  const pids=Array.isArray(found)?found:[found];same(pids.length,1,'Exactly one host owns the isolated test port');
  check(Number.isInteger(pids[0])&&pids[0]>0,'Test host PID is known');hostPid=pids[0];
  const executable=await powershell(`(Get-CimInstance Win32_Process -Filter "ProcessId=${hostPid}").ExecutablePath | ConvertTo-Json -Compress`);
  check(typeof executable==='string'&&path.isAbsolute(executable),'Test host executable location is known');
  runtime=path.join(path.dirname(executable),'autoaim_bridge','bin','runtime');
  calibrationFile=path.join(path.dirname(executable),'autoaim_bridge','bin','hit-calibration.json');
}
async function workers(){
  const found=await powershell(`@(Get-CimInstance Win32_Process -Filter "ParentProcessId=${hostPid}" | Where-Object { $_.Name -eq 'whuga-autoaim-game.exe' } | Select-Object ProcessId,ParentProcessId) | ConvertTo-Json -Compress`);
  return found===null?[]:Array.isArray(found)?found:[found];
}
async function resourcesGone(pids,label){
  let remaining=[],directories=[];const end=Date.now()+5000;
  do{
    remaining=(await workers()).filter(item=>pids.includes(item.ProcessId));
    directories=pids.filter(pid=>fs.existsSync(path.join(runtime,String(pid))));
    if(!remaining.length&&!directories.length)break;await wait(100);
  }while(Date.now()<end);
  same(remaining,[],`${label}: child workers exited`);same(directories,[],`${label}: new runtime directories removed`);
}

async function identityAndInput(first,second){
  const fixture=newSession();const {payload}=await packet(fixture,first);
  for(const [label,change,code] of [
    ['missing token',p=>{delete p.token;},401],['invalid token',p=>{p.token='invalid-seat';},401],
    ['wrong round',p=>{p.round++;},409],['wrong life',p=>{p.lifeId++;},409],
    ['missing round',p=>{delete p.round;},409],['missing life',p=>{delete p.lifeId;},409],
    ['outer prediction',p=>{p.prediction={speed:99};},400],
    ['client prediction',p=>{p.observation.prediction={speed:99,gravity:0,delaySeconds:0,origin:[0,0,0]};},400],
    ['target truth',p=>{p.observation.truth={position:[1,2,3]};},400],
    ['observer position',p=>{p.observation.observer={position:[1,2,3]};},400],
    ['own velocity',p=>{p.observation.ownVelocity=[1,2,3];},400],
    ['camera hidden position',p=>{p.observation.camera.position=[1,2,3];},400]
  ]){const changed=clone(payload);change(changed);await rejected(changed,code,label);}
  await close(fixture.id);
  const future=newSession(),futurePacket=(await packet(future,second)).payload;futurePacket.observation.time+=1;
  await rejected(futurePacket,409,'future observation time');await close(future.id);
  const old=newSession(),oldPacket=(await packet(old,first)).payload;await wait(650);
  await rejected(oldPacket,409,'observation older than half a second');await close(old.id);
  console.log('PASS token/round/life validation, client prediction/truth rejection, old/future observation time');
}

async function emptyAndTombstones(token){
  const session=newSession();const first=(await packet(session,token)).payload;
  const result=await success('/api/aim/game',first);echo(result,first);
  same(result.status,'lost','Empty observation is target loss');same(result.valid,false,'Empty observation has no camera command');
  same(result.predictionApplied,false,'No target means no fabricated prediction');
  const duplicate=clone(first);duplicate.observation.reset=false;
  await rejected(duplicate,400,'duplicate frame');
  const observed=await workers();same(observed.length,1,'Legal empty frame creates one isolated worker');
  const pids=observed.map(item=>item.ProcessId);check(fs.existsSync(path.join(runtime,String(pids[0]))),'Worker has its own runtime directory');
  await close(session.id);await close(session.id);await resourcesGone(pids,'Empty-frame close');
  const late=(await packet(session,token,{reset:true})).payload;
  await rejected(late,409,'closed game session cannot be recreated by late frame');
  const neverStarted=newSession();await close(neverStarted.id);
  await rejected((await packet(neverStarted,token)).payload,409,'close-before-step tombstone blocks late creation');
  same(await workers(),[],'Rejected late requests create no worker');
  console.log('PASS empty observations, duplicate rejection, worker/directory cleanup and game-close tombstones');
}

async function hostPrediction(token){
  const session=newSession(),{payload,state}=await packet(session,token,{visible:true});
  const result=await success('/api/aim/game',payload);echo(result,payload);
  const me=owner(state),profile=state.simulation;
  same(profile.inheritShooterMotion,true,'Normal public game profile inherits shooter motion only inside game physics');
  same(result.source,'luojiafox-cpp-game-geometry-planner','Formal game invokes the original Planner');
  same(result.coordinateFrame,'rotation-stabilized-camera-origin','Original rotation-only origin semantics');
  same(result.inputProfile,'competition-observation-v1','Original input contract is explicit');
  same(result.predictionApplied,true,'Host requested game prediction');same(result.planControl,true,'Known reachable fixture has a plan');
  same(result.valid,true,'Known reachable fixture controls the virtual view');
  near(result.projectileSpeed,profile.roles[String(me.role)].speedMetresPerSecond,1e-9,'Speed comes from this role in host configuration');
  near(result.gravity,profile.gravity,1e-9,'Gravity comes from host configuration');
  near(result.projectileSpeed,22,1e-9,'Current game speed');near(result.gravity,9.7833,1e-9,'Current game gravity');
  check(result.predictionDelaySeconds>=0&&result.predictionDelaySeconds<=.5,'Host supplies bounded observation age');
  check(Number.isFinite(result.yaw)&&Number.isFinite(result.pitch),'Prediction angles are finite');
  if(fs.existsSync(calibrationFile)){
    const expected=JSON.parse(fs.readFileSync(calibrationFile,'utf8'));
    same(result.quality?.calibration?.profileId,expected.profileId,'Calibration profile survives the actual worker/Host transport');
    same(result.quality?.calibration?.inputFiles,expected.inputFiles,'UTF-8 provenance paths survive without ANSI corruption or invalid JSON escapes');
    if(expected.validated===false)same(result.quality?.probability,null,'Rejected calibration never transports a numerical probability');
  }
  // Independently integrate the returned ideal angle using the public game rules.
  // The reference rectangle is generated here; no enemy state was read for it.
  const flight=4/(result.projectileSpeed*Math.cos(result.predictedTargetPitch));
  const height=result.projectileSpeed*Math.sin(result.predictedTargetPitch)*flight-.5*result.gravity*flight*flight;
  near(height,0,.003,'Predicted angle follows the shared gravity trajectory');
  near(result.predictedTargetYaw,0,.003,'Predicted direction follows the synthetic visible rectangle');
  const observed=await workers();same(observed.length,1,'Only this profile fixture uses a worker');
  await close(session.id);await resourcesGone(observed.map(item=>item.ProcessId),'Prediction close');
  console.log(`PASS Host-injected role ${me.role} speed/gravity and observed-frame Planner output`);
}

async function main(){
  let failure;
  try{
    await identifyHost();
    const info=await success('/api/info');same(info.mode,'duel','Use a new duel test room');same(info.room.seats,2,'Use exactly two test seats');
    check(info.room.players.every(player=>!player.online),'Refuse to join a room containing another player');
    same(await workers(),[],'Refuse a host with existing algorithm sessions');
    const status=await success('/api/aim/status');same(status.engine,'luojiafox-cpp-planner','Latest formal game bridge');same(status.available,true,'Worker is installed');
    const first=await join(1,0),waiting=newSession();
    const initial=await packet(waiting,first);same(initial.state.phase,'waiting','Single seat is inactive');
    await rejected(initial.payload,409,'inactive waiting player');await close(waiting.id);
    const second=await join(3,1);same((await snapshot(first)).phase,'playing','Two test seats start the isolated match');
    await identityAndInput(first,second);await emptyAndTombstones(first);await hostPrediction(first);await hostPrediction(second);
    const oldLife=newSession(),oldPacket=(await packet(oldLife,first)).payload;
    await leave(second);const resetState=await snapshot(first);same(resetState.phase,'waiting','Leaving second seat resets test room');
    await rejected(oldPacket,409,'previous-round frame after seat leaves');
    const nowInactive=newSession();await rejected((await packet(nowInactive,first)).payload,409,'remaining waiting seat cannot aim');
    await close(nowInactive.id);await close(oldLife.id);await leave(first);
  }catch(error){failure=error;throw error;}
  finally{
    const errors=[];
    for(const session of [...sessions])try{await close(session);}catch(error){errors.push(error.message);}
    for(const token of [...seats])try{await leave(token);}catch(error){errors.push(error.message);}
    if(errors.length){if(failure)console.error('CLEANUP FAIL '+errors.join('; '));else throw Error('Cleanup failed: '+errors.join('; '));}
  }
  same(sessions.size,0,'All test sessions released');same(seats.size,0,'Both test seats released');
  same(await workers(),[],'No worker remains under the isolated test host');
  console.log(`PASS ${checks} checks against ${base.origin}; host PID ${hostPid}; all test seats/sessions released, no browser or firing requests.`);
}
main().catch(error=>{console.error('FAIL '+error.message);process.exitCode=1;});
