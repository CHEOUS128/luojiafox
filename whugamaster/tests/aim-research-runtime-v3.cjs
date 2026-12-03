'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawn,spawnSync}=require('node:child_process'),{createInterface}=require('node:readline');
const {createHash}=require('node:crypto'),{geometry}=require('../autoaim_bridge/tests/game-body-geometry.cjs');
const root=path.resolve(__dirname,'..');
const {makeUniformSource,geometryForMode}=require('./uniform-body-geometry.cjs');
const sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
function rpc(executable,args=[],{allowError=false}={}) {
  const child=spawn(executable,args,{cwd:path.dirname(executable),windowsHide:true});
  let pending=null,stderr='',closed=false;
  const fail=error=>{if(pending){clearTimeout(pending.timer);pending.reject(error);pending=null;}};
  child.stderr.on('data',b=>{stderr=(stderr+b).slice(-6000);});
  createInterface({input:child.stdout}).on('line',line=>{
    if(!pending)return;const p=pending;pending=null;clearTimeout(p.timer);
    try {const response=JSON.parse(line);if(response.error&&!allowError)throw Error(response.error);p.resolve(response);}catch(error){p.reject(error);}
  });
  child.on('error',fail);child.on('exit',code=>{closed=true;fail(Error(`${path.basename(executable)} exited ${code}: ${stderr}`));});
  return {ask(value){assert.ok(!pending,'RPC supports one outstanding request');if(closed)return Promise.reject(Error('RPC closed'));
    return new Promise((resolve,reject)=>{pending={resolve,reject,timer:setTimeout(()=>{fail(Error('RPC timeout '+stderr));child.kill();},30000)};child.stdin.write(JSON.stringify(value)+'\n');});},
    async close(){child.stdin.end();if(!closed)await new Promise(resolve=>{const timer=setTimeout(()=>{if(!closed)child.kill();resolve();},3000);child.once('exit',()=>{clearTimeout(timer);resolve();});});}};
}
function compileFixture(directory,{geometryMode='ideal'}={}) {
  fs.mkdirSync(directory,{recursive:true});
  const source=fs.readFileSync(path.join(root,'src/Game.cs'),'utf8'),hook='        MoveVehicles();';
  assert.equal(source.split(hook).length-1,1,'guarded movement hook');
  const gameSource=path.join(directory,'Game.benchmark.cs');fs.writeFileSync(gameSource,source.replace(hook,'        BenchmarkMoveVehicles();'));
  const exe=path.join(directory,'hit-benchmark-process.exe');
  const bodySource=geometryMode==='public-uniform'?path.join(directory,'ArcadeBody.uniform.cs'):path.join(root,'src/ArcadeBody.cs');
  if(geometryMode==='public-uniform')fs.writeFileSync(bodySource,makeUniformSource(fs.readFileSync(path.join(root,'src/ArcadeBody.cs'),'utf8')));
  const names=['ArcadeBody','ArenaTerrain','GameSimulation','SeasonRules','VehicleContact','GamePings','CupProps','CupBattle','GameShotTelemetry'];
  const compiler=path.join(process.env.WINDIR||'C:/Windows','Microsoft.NET/Framework64/v4.0.30319/csc.exe');
  const args=['/nologo','/optimize+','/codepage:65001','/r:System.Core.dll','/r:System.Web.Extensions.dll',
    '/resource:'+path.join(root,'simulation-profile.json')+',simulation-profile.json','/out:'+exe,
    gameSource,...names.map(n=>n==='ArcadeBody'?bodySource:path.join(root,'src',n+'.cs')),path.join(__dirname,'HitResearchProcess.cs')];
  const build=spawnSync(compiler,args,{encoding:'utf8',windowsHide:true});assert.ifError(build.error);assert.equal(build.status,0,build.stdout+build.stderr);return exe;
}
const camera={width:640,height:360,fx:180/Math.tan(31*Math.PI/180),fy:180/Math.tan(31*Math.PI/180),cx:319.5,cy:179.5};
// Noise is keyed by sensor event/physical corner, so candidate-dependent visible
// counts do not shift the random stream. IDs remain inside the sensor fixture.
function unit(seed,frame,board,corner,axis,salt=0) {
  let n=(seed^Math.imul(frame+1,0x45d9f3b)^Math.imul(board+3,0x119de1f3)^Math.imul(corner+7,0x3449)^Math.imul(axis+11,0x9e3779b9)^salt)>>>0;
  n=Math.imul(n^(n>>>16),0x7feb352d);n=Math.imul(n^(n>>>15),0x846ca68b);return ((n^(n>>>16))>>>0)+.5;
}
function gaussian(seed,frame,b,c,a){return Math.sqrt(-2*Math.log(unit(seed,frame,b,c,a)/4294967296))*Math.cos(2*Math.PI*unit(seed,frame,b,c,a,0x5a5a)/4294967296);}
function cameraAtScale(scale=1) {
  assert.ok(Number.isFinite(scale)&&scale>=.5&&scale<=4);
  return {...camera,width:Math.round(camera.width*scale),height:Math.round(camera.height*scale),
    fx:camera.fx*scale,fy:camera.fy*scale,cx:(camera.cx+.5)*scale-.5,cy:(camera.cy+.5)*scale-.5};
}
function projectVisible(state,view,{seed,frame,noisePixels=0,shuffle=true,sensorCamera=camera,
  geometryMode='ideal',sizeScale=1,correlatedPixels=0,outlierPixels=0,dropRate=0,occlusionMs=0}) {
  assert.ok(['ideal','public-front','public-uniform'].includes(geometryMode));
  // Scheduled losses belong to the sensor only. The algorithm receives an
  // empty list, never the script name, loss flag, or true physical pose.
  if(unit(seed,frame,0,0,0,0x4949)/4294967296<dropRate ||
    (occlusionMs>0 && frame%180>=90 && frame%180<90+Math.ceil(occlusionMs*.06)))return [];
  const cam=sensorCamera;
  const {target,observer}=state,panels=geometryForMode(target.role,geometryMode),cy=Math.cos(view.yaw),sy=Math.sin(view.yaw),cp=Math.cos(view.pitch),sp=Math.sin(view.pitch),armors=[];
  for(let i=0;i<4;i++) {
    const p=panels[i],angle=target.yaw+i*Math.PI/2,normal=[Math.cos(angle),0,Math.sin(angle)],right=[Math.sin(angle),0,-Math.cos(angle)];
    const center=[target.position[0]+p.radius*normal[0],target.position[1]+p.centerHeight,target.position[2]+p.radius*normal[2]];
    if(normal.reduce((s,v,k)=>s+v*(observer.position[k]-center[k]),0)<=0)continue;
    let good=true;
    const points=[[-1,1],[1,1],[1,-1],[-1,-1]].map(([r,u],corner)=>{
      const world=center.map((v,k)=>v+right[k]*r*p.width/2+(k===1?u*p.height/2:0)),delta=world.map((v,k)=>v-observer.position[k]);
      const f=delta[0]*cy+delta[2]*sy,depth=f*cp+delta[1]*sp;if(depth<=.035||depth>50)good=false;
      return [cam.cx+cam.fx*(delta[2]*cy-delta[0]*sy)/depth+noisePixels*gaussian(seed,frame,i,corner,0)+correlatedPixels*gaussian(seed,frame,i,9,0)+(corner===0?outlierPixels*gaussian(seed,frame,i,15,0):0),
        cam.cy-cam.fy*(delta[1]*cp-f*sp)/depth+noisePixels*gaussian(seed,frame,i,corner,1)+correlatedPixels*gaussian(seed,frame,i,9,1)+(corner===0?outlierPixels*gaussian(seed,frame,i,15,1):0)];
    });
    if(!good||points.some(([x,y])=>x<0||x>cam.width-1||y<0||y>cam.height-1)||points.some((p,j)=>Math.hypot(p[0]-points[(j+1)%4][0],p[1]-points[(j+1)%4][1])<2))continue;
    // public-front deliberately gives every face the same declared size for
    // that public class. It cannot select the true side identity. This is a
    // size-mismatch sensitivity tier, not successful panel classification.
    const declared=geometryMode==='ideal'?p:panels[0];
    armors.push({points,color:'blue',number:target.role,type:target.role===1?'big':'small',width:declared.width*sizeScale,height:declared.height*sizeScale});
  }
  if(shuffle)for(let i=armors.length-1;i>0;i--){const j=Math.floor(unit(seed,frame,0,0,i,0x1234)/4294967296*(i+1));[armors[i],armors[j]]=[armors[j],armors[i]];}
  return armors;
}
module.exports={root,sha,rpc,compileFixture,camera,cameraAtScale,projectVisible,unit};
