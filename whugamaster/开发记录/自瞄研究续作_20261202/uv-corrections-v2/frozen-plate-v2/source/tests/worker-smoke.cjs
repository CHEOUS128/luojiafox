'use strict';
// Local process tests only. Coordinates describe an upright virtual game panel.
const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const path = require('node:path');
const executable = process.env.WHUGA_WORKER_EXE ? path.resolve(process.env.WHUGA_WORKER_EXE) : path.resolve(__dirname, '../bin/whuga-autoaim-worker.exe');
const gameTiming=process.argv.includes('--game-tracking')||path.basename(executable).toLowerCase()==='whuga-autoaim-game.exe';
const camera = {width:960,height:540,fx:600,fy:600,cx:480,cy:270};
const schema = 'whuga-observation-v1';
const session = '0123456789abcdef0123456789abcdef';
let checks = 0;
function ok(condition, message) {assert.ok(condition, message); checks++;}
function close(value, expected, tolerance, message) {ok(Math.abs(value-expected)<=tolerance, `${message}: ${value} vs ${expected}`);}

// Independent renderer-style projection: game world has Y up, yaw zero +X,
// positive yaw turns toward +Z; image V points down.
function projected(center, width, height, yaw=0, pitch=0, lens=camera) {
  return [[-1,1],[1,1],[1,-1],[-1,-1]].map(([right,up]) => {
    const [x,y,z] = [center[0],center[1]+up*height/2,center[2]+right*width/2];
    const forward = x*Math.cos(yaw)+z*Math.sin(yaw);
    const side = -x*Math.sin(yaw)+z*Math.cos(yaw);
    const depth = forward*Math.cos(pitch)+y*Math.sin(pitch);
    const vertical = y*Math.cos(pitch)-forward*Math.sin(pitch);
    return [lens.cx+lens.fx*side/depth,lens.cy-lens.fy*vertical/depth];
  });
}
function observation(center=[3,0,0], width=.247, height=.1736, yaw=0, pitch=0, lens=camera) {
  return {points:projected(center,width,height,yaw,pitch,lens),color:'red',number:3,type:'small',width,height};
}
function frame(seq, armors, extra={}) {return {schema,session,seq,time:seq*.02,reset:seq===1,camera,yaw:0,pitch:0,armors,...extra};}
function run(frames) {
  const result = spawnSync(executable, {input:frames.map(value=>typeof value==='string'?value:JSON.stringify(value)).join('\n')+'\n',encoding:'utf8',timeout:20000,maxBuffer:4*1024*1024,windowsHide:true});
  assert.ifError(result.error);
  assert.equal(result.status,0, result.stderr);
  const output = result.stdout.trim().split(/\r?\n/).map(line=>JSON.parse(line));
  assert.equal(output.length,frames.length, result.stdout+'\n'+result.stderr);
  return output;
}

const simple = run([frame(1,[observation()])])[0];
ok(simple.valid,'known projected game panel is solved');
ok(simple.status==='detecting','first visible panel starts detecting');
ok(simple.source==='luojiafox-cpp-game-geometry','source identifies the actual reuse');
close(simple.position[0],3,.002,'known X recovered');
close(simple.position[1],0,.002,'known lateral coordinate recovered');
close(simple.position[2],0,.002,'known vertical coordinate recovered');
close(simple.yaw,0,.002,'forward camera yaw');
close(simple.pitch,0,.002,'forward camera pitch');
ok(!Object.hasOwn(simple,'fire') && !Object.hasOwn(simple,'shoot'),'worker has no firing output');

for (const [yaw,pitch] of [[.2,.1],[-.2,-.1],[0,.3]]) {
  const center=[3,.15,.25];
  const result=run([frame(1,[observation(center,.247,.1736,yaw,pitch)],{yaw,pitch})])[0];
  ok(result.valid,'camera rotation case solved');
  close(result.position[0],center[0],.004,'rotating camera preserves scene X');
  close(result.position[1],-center[2],.004,'game +Z maps to auto -Y');
  close(result.position[2],center[1],.004,'game +Y maps to auto +Z');
  close(result.yaw,Math.atan2(center[2],center[0]),.003,'world sight yaw');
  close(result.pitch,Math.atan2(center[1],Math.hypot(center[0],center[2])),.003,'world sight pitch');
}

for (const [width,height] of [[.41,.21],[.13,.31]]) {
  const result=run([frame(1,[observation([4,0,.3],width,height)])])[0];
  ok(result.valid,'per-observation dimensions accepted');
  close(result.position[0],4,.004,'different virtual geometry keeps correct distance');
  close(result.position[1],-.3,.004,'different virtual geometry keeps correct lateral position');
}

const sequence=[];
const visibleFrames=gameTiming?7:5,totalFrames=gameTiming?17:21;
for(let i=1;i<=visibleFrames;i++)sequence.push(frame(i,[observation()]));
for(let i=visibleFrames+1;i<=totalFrames;i++)sequence.push(frame(i,[]));
const states=run(sequence);
if(gameTiming){
  ok(states[4].status==='detecting'&&!states[4].controlEligible,'five 20 ms observations have not yet provided 120 ms confirmation');
  ok(states[6].status==='tracking'&&states[6].controlEligible,'seven 20 ms observations provide 120 ms confirmation');
  ok(states[7].status==='temp_lost'&&states[7].valid&&states[7].controlEligible,'short loss retains bounded prediction');
  ok(states[15].status==='temp_lost','180 ms since last match is inside the game grace period');
  ok(states[16].status==='lost'&&!states[16].valid&&!states[16].controlEligible,'200 ms since last match stops prediction');
  ok(states[6].matchedThisFrame&&states[6].lastMatchAge===0,'matching diagnostics identify a fresh observation');
  ok(!states[7].matchedThisFrame,'prediction-only result is never described as a match');
  close(states[7].lastMatchAge,.02,1e-6,'loss age is measured in simulated seconds');
}else{
  ok(states[4].status==='tracking','five observations reach original tracking state');
  ok(states[5].status==='temp_lost' && states[5].valid,'first missing observation retains prediction');
  ok(states[19].status==='temp_lost','fifteen missing observations retain original temporary state');
  ok(states[20].status==='lost' && !states[20].valid,'sixteenth missing observation loses target');
}
const repeated=run(sequence);
for(let i=0;i<states.length;i++) {
  const a={...states[i]},b={...repeated[i]};delete a.processingMs;delete b.processingMs;
  assert.deepEqual(a,b,'same simulated time produces repeatable estimates');checks++;
}

const malformed=frame(1,[observation()]);malformed.armors[0].points=[[1,1],[2,2],[3,3],[4,4]];
const recovered=run([malformed,frame(2,[observation()])]);
ok(recovered[0].status==='error' && !recovered[0].valid,'degenerate observation rejected');
ok(recovered[1].valid,'worker remains usable after malformed frame');
const invalid=run([frame(1,[observation()]),frame(1,[observation()],{reset:false})]);
ok(invalid[1].status==='error','duplicate sequence rejected');
console.log(JSON.stringify({test:'whuga-worker-smoke',trackingPolicy:gameTiming?'game-seconds':'legacy-frame-counts',checks,passed:true}));
