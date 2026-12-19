'use strict';
// Local WebGL integration only. No inference worker or projectile process.
const fs=require('node:fs'),path=require('node:path'),http=require('node:http'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process'),{createHash}=require('node:crypto');
const {chromium}=require('playwright'),M=require('./building-fixture-math.cjs'),G=require('./building-glb.cjs');
const root=path.resolve(__dirname,'..'),option=(k,d)=>process.argv.find(a=>a.startsWith('--'+k+'='))?.slice(k.length+3)??d;
const output=path.resolve(option('output',path.join(process.env.TEMP||process.cwd(),'whuga-model-inspection-20261202/frontend-tests')));
fs.mkdirSync(output,{recursive:true});const assetDir=path.resolve(option('asset-dir',path.join(root,'arena'))),assetBytes=fs.readFileSync(path.join(assetDir,'buildings-v1.json')),asset=JSON.parse(assetBytes);
const bodyFile=option('bodies',path.join(process.env.TEMP||process.cwd(),'whuga-model-inspection-20261202/bodies.json')),body=fs.readFileSync(bodyFile);
const baselineRef=option('baseline-ref','97e304acd42111e36f4efe0880b8ccc993912e52'),resolved=spawnSync('git',['rev-parse','--verify',baselineRef+'^{commit}'],{cwd:root,encoding:'utf8',windowsHide:true});assert.equal(resolved.status,0,resolved.stderr);const baselineCommit=resolved.stdout.trim();
const old=spawnSync('git',['show',baselineCommit+':whugamaster/web/arena-render.js'],{cwd:root,encoding:'utf8',windowsHide:true});assert.equal(old.status,0,old.stderr);const baselineRendererSha256=createHash('sha256').update(old.stdout).digest('hex');
function court(){const p=[[-14,-.01,-8],[14,-.01,-8],[14,-.01,8],[-14,-.01,8]],ix=[0,1,2,0,2,3],b=Buffer.alloc(24+p.length*16+ix.length*4+4);b.write('RMUF27V1');[p.length,ix.length,1,1].forEach((v,i)=>b.writeUInt32LE(v,8+i*4));p.forEach((q,i)=>{q.forEach((v,k)=>b.writeInt16LE(Math.round(v*1024),24+i*16+k*2));b.fill(140,24+i*16+8,24+i*16+12)});ix.forEach((v,i)=>b.writeUInt32LE(v,24+p.length*16+i*4));b.fill(255,b.length-4);return b;}
const cached=new Map([['/bodies.json',body],['/building-assets.json',assetBytes],['/guard.mesh',court()],['/arena/light.mesh',fs.readFileSync(path.join(assetDir,'game-cup-static.mesh'))],['/baseline-render.js',Buffer.from(old.stdout)]]);
if(option('debug-corners','0')==='1'){
 let source=fs.readFileSync(path.join(root,'web/arena-render.js'),'utf8');
 source=source.replace('const counts=new Map();for(let i=0;i<pixels.length;i+=4)if(pixels[i])','const debug=[];const counts=new Map();for(let i=0;i<pixels.length;i+=4)if(pixels[i])');
 source=source.replace("if(points.some((p,i)=>Math.hypot(p[0]-points[(i+1)%4][0],p[1]-points[(i+1)%4][1])<2)||!points.every(p=>visibleCorner(points,p,id)))continue;","debug.push({key:b.id+'/'+s.id,points,count:counts.get(id),cornerVisible:points.map(p=>visibleCorner(points,p,id))});if(points.some((p,i)=>Math.hypot(p[0]-points[(i+1)%4][0],p[1]-points[(i+1)%4][1])<2)||!points.every(p=>visibleCorner(points,p,id)))continue;");
 source=source.replace('arena.info.lastBuildingObservation={visibleSurfaceKeys};','arena.info.lastBuildingObservation={visibleSurfaceKeys,debug};');cached.set('/arena-render.js',Buffer.from(source));
}
const server=http.createServer((req,res)=>{let p=new URL(req.url,'http://127.0.0.1').pathname;
 if(p==='/'||p==='/baseline'){const baseline=p==='/baseline';res.setHeader('content-type','text/html; charset=utf-8');res.end('<!doctype html><meta charset="utf-8"><style>html,body{margin:0;background:#18222c}canvas{width:960px;height:540px}</style><canvas id="field"></canvas><script src="/venue-hall.js"></script><script src="'+(baseline?'/baseline-render.js':'/arena-render.js')+'"></script>');return;}
 let b=cached.get(p);if(!b&&['/arena-render.js','/venue-hall.js'].includes(p))b=fs.readFileSync(path.join(root,'web',p.slice(1)));if(!b){res.statusCode=404;res.end();return;}res.setHeader('content-type',p.endsWith('.js')?'text/javascript':p.endsWith('.json')?'application/json':'application/octet-stream');res.end(b);
});
const checks=[],errors=[],records=[];const check=(ok,name,data)=>{checks.push({name,passed:!!ok,...data});};
async function main(){await new Promise(r=>server.listen(0,'127.0.0.1',r));const url='http://127.0.0.1:'+server.address().port,browser=await chromium.launch({channel:'msedge',args:['--no-proxy-server','--enable-unsafe-swiftshader']});
 try{
 async function pageAt(route){const p=await browser.newPage({viewport:{width:1100,height:650}});p.on('pageerror',e=>errors.push(e.message));await p.goto(url+route);await p.evaluate(async()=>{await whugaArena.load(false,'/guard.mesh');});return p;}
 const baseline=await pageAt('/baseline'),page=await pageAt('/');
 const guard=async(p,lambda)=>p.evaluate(async lambda=>{
  const actor=(slot,x,z,team)=>({slot,role:3,team,x:50+x/.28,z:30+z/(16/60),y:0,yaw:slot?Math.PI:0,bodyYaw:slot?Math.PI:0,roll:[0,0,0,0],groundY:0,eyeHeight:.48,bodyHeight:.62,bodyScale:2/3,online:true,respawn:0,hp:100,stance:'standing'});
  const state={tick:60,simulation:{tickHz:60},me:0,mode:'duel',world:{width:100,depth:60},center:{x:50,y:0,z:30,r:1},players:[actor(0,0,0,1),actor(1,3,0,0)],balls:[],impacts:[],structures:[],logistics:lambda===null?[]:[{team:1,coefficient:lambda}]};
  const c=document.querySelector('canvas');whugaArena.draw(c,state,0,0,960,false,5*Math.PI/180);const pixels=c.getContext('2d').getImageData(0,0,c.width,c.height).data;const digest=Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',pixels))).map(x=>x.toString(16).padStart(2,'0')).join('');
  const a=whugaArena.observeMain(c,state,0,5*Math.PI/180);return {digest,packet:{schema:a.schema,camera:a.camera,yaw:a.yaw,pitch:a.pitch,armors:a.armors},canvas:[c.width,c.height],raster:whugaArena.info.lastRaster};
 },lambda);
 const a=await guard(baseline,null),b=await guard(page,1),implicit=await guard(page,null),low=await guard(page,.5);
 check(a.digest===b.digest,'lambda1 vehicle pixels equal frozen baseline',{before:a.digest,after:b.digest});check(JSON.stringify(a.packet)===JSON.stringify(b.packet),'lambda1 vehicle observation exact frozen-baseline parity',{armors:b.packet.armors.length});check(b.digest===implicit.digest&&JSON.stringify(b.packet)===JSON.stringify(implicit.packet),'missing logistics equals lambda1');
 check(low.canvas[0]===b.canvas[0]&&low.canvas[1]===b.canvas[1]&&low.raster.width===b.raster.width/2&&low.raster.height===b.raster.height/2,'lambda reduces raster and keeps display canvas full size',{full:b.raster,half:low.raster});
 check(low.packet.camera.width===b.packet.camera.width/2&&low.packet.camera.height===b.packet.camera.height/2,'lambda also reduces normal R ideal sampling dimensions');check(low.digest!==b.digest,'lambda degraded view visibly changes pixels');records.push({guard:{original:a,candidate:b,half:low}});
 await baseline.close();
 const runView=async({buildingId,surfaceId,open=0,phase=0,dead=false,flipTeam=false,label,eyeOverride,targetOverride,quiet=false})=>{
  const b=asset.buildings.find(b=>b.id===buildingId),s=b.surfaces.find(s=>s.id===surfaceId),part=b.parts.find(p=>p.id===s.partId),matrix=M.partMatrix(b,part,{open,phase}),center=G.scale(s.corners.reduce((a,p)=>G.add(a,p),[0,0,0]),.25),target=targetOverride||G.point(matrix,center),normal=G.unit(G.vector(matrix,s.normal)),eye=eyeOverride||G.add(target,G.scale(normal,2.2)),states=M.structures(asset,{open,phase});const live=states.find(v=>v.id===buildingId);if(dead)live.alive=false;if(flipTeam)live.team=1-live.team;
  const result=await page.evaluate(async({states,eye,target,observerTeam})=>{
   const look=Math.atan2(target[2]-eye[2],target[0]-eye[0]),pitch=5*Math.PI/180+Math.atan2(target[1]-eye[1],Math.hypot(target[0]-eye[0],target[2]-eye[2]));
   const me={slot:0,role:3,team:observerTeam,x:50+eye[0]/.28,z:30+eye[2]/(16/60),y:eye[1]-.48,yaw:look,bodyYaw:look,roll:[0,0,0,0],groundY:0,eyeHeight:.48,bodyHeight:.62,bodyScale:2/3,online:true,respawn:0,hp:100,stance:'standing'};
   const state={tick:120,simulation:{tickHz:60},me:0,mode:'outpost',world:{width:100,depth:60},center:{x:50,y:0,z:30,r:1},players:[me],balls:[],impacts:[],structures:states,logistics:[{team:observerTeam,coefficient:1}]};
   const canvas=document.querySelector('canvas');whugaArena.draw(canvas,state,0,look,960,false,pitch);const pixels=canvas.getContext('2d').getImageData(0,0,canvas.width,canvas.height).data;let green=0,red=0,blue=0;for(let i=0;i<pixels.length;i+=4){if(pixels[i+1]>120&&pixels[i]<60&&pixels[i+2]<60)green++;if(pixels[i]>150&&pixels[i+1]<100&&pixels[i+2]<100)red++;if(pixels[i+2]>150&&pixels[i]<100)blue++;}
   const normal=whugaArena.observeMain(canvas,state,look,pitch),building=whugaArena.observeBuildingsMain(canvas,state,look,pitch),diag=whugaArena.info.lastBuildingObservation;
   return {normal,building,diag,drawn:whugaArena.info.lastBuildingPartsDrawn,signals:{green,red,blue}};
  },{states,eye,target,observerTeam:1-b.home});
  if(quiet)return result;
  await page.screenshot({path:path.join(output,label+'.png')});records.push({label,buildingId,surfaceId,open,phase,dead,eye,result});
  check(result.drawn>0,label+' actual CAD parts rendered',{drawn:result.drawn});check(result.normal.armors.every(a=>a.number!==8&&a.number!==9),label+' normal R contains no building target');
  const keys=Object.keys(result.building).sort().join(',');check(keys==='armors,camera,pitch,schema,time,yaw',label+' independent packet uses only allowed fields');check(result.building.armors.every(a=>Object.keys(a).sort().join(',')==='color,height,number,points,type,width'),label+' no ids phase world pose or velocity in armor');
  return result;
 };
 const outpostViews=[];
 for(let i=0;i<3;i++){const r=await runView({buildingId:'red-outpost',surfaceId:'armor-module-'+i,label:'outpost-'+i});outpostViews.push(r);check(r.diag.visibleSurfaceKeys.includes('red-outpost/armor-module-'+i),'rotor '+i+' outer surface visible from external camera',{visible:r.diag.visibleSurfaceKeys});}
 const rotated=await runView({buildingId:'red-outpost',surfaceId:'armor-module-0',phase:Math.PI/3,label:'outpost-phase-60'});check(rotated.building.armors.some(a=>a.number===8),'rotated outpost independently observable');
 for(const b of asset.buildings.filter(b=>b.kind==='outpost')){
  const frame=b.parts.find(p=>p.id==='rotor-frame'),moving=[frame,...b.parts.filter(p=>p.id.startsWith('module-'))],fixed=b.parts.filter(p=>p.motionGroup==='static'),probe=frame.vertices[0],initial=M.partMatrix(b,frame,{phase:0});
  check(!!frame&&frame.faces.length===2602,b.id+' contains original connected 2374-triangle frame and 228-triangle brace',{sourceRecords:frame.sourceRecords.map(r=>({node:r.node,primitive:r.primitive,component:r.sourceConnectedComponent,triangles:r.faceCount}))});
  let maximumMatrixDifference=0,maximumRelativeDistanceError=0,maximumFixedDifference=0;
  for(const phase of [0,Math.PI/2,Math.PI]){
   const fm=M.partMatrix(b,frame,{phase});for(const p of moving){const pm=M.partMatrix(b,p,{phase});maximumMatrixDifference=Math.max(maximumMatrixDifference,...pm.map((v,k)=>Math.abs(v-fm[k])));if(p!==frame){const a=p.vertices[0],before=Math.hypot(...G.sub(G.point(initial,probe),G.point(M.partMatrix(b,p,{phase:0}),a))),after=Math.hypot(...G.sub(G.point(fm,probe),G.point(pm,a)));maximumRelativeDistanceError=Math.max(maximumRelativeDistanceError,Math.abs(before-after));}}
   for(const p of fixed){const m=M.partMatrix(b,p,{phase}),z=M.partMatrix(b,p,{phase:0});maximumFixedDifference=Math.max(maximumFixedDifference,...m.map((v,k)=>Math.abs(v-z[k])));}
   if(b.id==='red-outpost')await runView({buildingId:b.id,surfaceId:'armor-module-0',phase,label:'outpost-fixed-camera-'+Math.round(phase*180/Math.PI),eyeOverride:G.add(b.origin,[1.4,1.2,1.35]),targetOverride:G.add(b.origin,[0,.8,0])});
  }
  check(maximumMatrixDifference<1e-12&&maximumRelativeDistanceError<1e-12,b.id+' three boards and original common frame share one rigid rotor transform',{maximumMatrixDifference,maximumRelativeDistanceError});check(maximumFixedDifference===0,b.id+' column base and top remain fixed',{maximumFixedDifference});
 }
 const baseViews=[];
 for(const buildingId of ['red-base','blue-base'])for(let i=0;i<3;i++){
  const id=buildingId+'/side-'+i,base=asset.buildings.find(b=>b.id===buildingId),eyes=[];
  // First-contact visibility of one triangle is weaker than four visible image
  // corners. Keep both facts; search ordinary ground viewpoints, never erase
  // the retained radial-view failure or change collision geometry to pass.
  for(let deg=0;deg<360;deg+=10)eyes.push([base.origin[0]+1.6*Math.cos(deg*Math.PI/180),.48,base.origin[2]+1.6*Math.sin(deg*Math.PI/180)]);
  let found=null;const scan=[];
  for(const eye of eyes){const r=await runView({buildingId,surfaceId:'side-'+i,open:1,eyeOverride:eye,quiet:true}),closed=await runView({buildingId,surfaceId:'side-'+i,open:0,eyeOverride:eye,quiet:true});const visible=r.diag.visibleSurfaceKeys.includes(id);scan.push({eye,visible,closedVisible:closed.diag.visibleSurfaceKeys.includes(id),visibleSurfaceKeys:r.diag.visibleSurfaceKeys,debug:r.diag.debug});if(visible&&!found)found=eye;}
  records.push({label:buildingId+'-side-'+i+'-ground-scan',scan,criterion:'all four ideal image-corner footprints must be visible; no inferred hidden corner'});
  const eye=found||eyes[0],closed=await runView({buildingId,surfaceId:'side-'+i,open:0,eyeOverride:eye,label:buildingId+'-side-'+i+'-closed'}),opened=await runView({buildingId,surfaceId:'side-'+i,open:1,eyeOverride:eye,label:buildingId+'-side-'+i+'-opened'});baseViews.push({closed,opened});check(scan.every(v=>!v.closedVisible),buildingId+' side '+i+' occluded when closed at all sampled ground cameras',{visibleViews:scan.filter(v=>v.closedVisible).length,testedViews:scan.length});check(!!found,buildingId+' side '+i+' has open-state four-corner visible ground viewpoint',{eye:found,visibleViews:scan.filter(v=>v.visible).length,testedViews:scan.length});
 }
 const alive=await runView({buildingId:'red-base',surfaceId:'dart-detector',open:1,label:'base-alive-signals'}),dead=await runView({buildingId:'red-base',surfaceId:'dart-detector',open:1,dead:true,label:'base-dead-signals'}),rebuild=await runView({buildingId:'red-base',surfaceId:'dart-detector',open:1,flipTeam:true,label:'base-rebuilt-blue'});
 check(dead.signals.green<alive.signals.green&&dead.signals.red<alive.signals.red,'destroyed signals switch off while CAD geometry remains',{alive:alive.signals,dead:dead.signals});check(rebuild.signals.green>dead.signals.green&&rebuild.signals.blue>alive.signals.blue,'rebuilt guide light and new-team signal restore',{rebuilt:rebuild.signals});
 await page.close();check(errors.length===0,'no JavaScript or WebGL shader page errors',{errors});
 }finally{await browser.close();await new Promise(r=>server.close(r));}
 const result={schema:'whuga-building-edge-render-check-v1',passed:checks.every(c=>c.passed),checks:checks.length,newProjectileEmissions:0,baselineRef,baselineCommit,baselineRendererSha256,assetSha256:createHash('sha256').update(assetBytes).digest('hex'),rendererSha256:createHash('sha256').update(fs.readFileSync(path.join(root,'web/arena-render.js'))).digest('hex'),items:checks,records,scope:'Headless Edge actual WebGL with isolated floor, exact CAD parts and synthetic server poses; not normal-room F11, inference, hit-rate or external-control acceptance.'};fs.writeFileSync(path.join(output,'result.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify({passed:result.passed,checks:checks.length,failed:checks.filter(c=>!c.passed),output}));if(!result.passed)process.exitCode=1;
}
main().catch(error=>{fs.writeFileSync(path.join(output,'failure.json'),JSON.stringify({passed:false,error:error.stack},null,2));console.error(error.stack);server.close();process.exitCode=1;});
