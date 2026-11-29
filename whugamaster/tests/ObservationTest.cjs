'use strict';
// Start this local-only fixture, then open the printed URL in a WebGL2 browser.
// It reads the running room's model catalog, but never joins a seat or sends game input.
// The current renderer source is tested without replacing the running game EXE.
const http=require('node:http');
const fs=require('node:fs');
const path=require('node:path');
const room=new URL(process.argv[2]||'http://127.0.0.1:47826');
const port=Number(process.argv[3]||47837);
if(!['localhost','127.0.0.1','[::1]'].includes(room.hostname))throw Error('Use a localhost room.');
if(!Number.isInteger(port)||port<1024||port>65535)throw Error('Invalid fixture port.');
const web=path.join(__dirname,'..','web');
function court(){
  const points=[[-6,0,-4],[6,0,-4],[6,0,4],[-6,0,4],[-1,0,-.85],[-1,1.5,-.85],[-1,1.5,.85],[-1,0,.85]];
  const indices=[0,1,2,0,2,3,4,5,6,4,6,7],b=Buffer.alloc(24+16*points.length+indices.length*4+4);
  b.write('RMUF27V1');[points.length,indices.length,1,1].forEach((v,i)=>b.writeUInt32LE(v,8+4*i));
  points.forEach((p,i)=>{const j=24+16*i;p.forEach((v,k)=>b.writeInt16LE(Math.round(v*1024),j+2*k));b.fill(170,j+8,j+12);});
  indices.forEach((v,i)=>b.writeUInt32LE(v,24+16*points.length+4*i));b.fill(255,b.length-4);return b;
}
const html=String.raw`<!doctype html><meta charset="utf-8"><title>装甲观测接口检查</title>
<canvas id="field" width="800" height="450" style="width:800px;height:auto;max-width:100%"></canvas><pre id="result">正在检查…</pre>
<script src="/venue-hall.js"></script><script src="/arena-render.js"></script><script>
(async()=>{
  const checks=[],details={};
  function check(name,ok){checks.push({name,pass:!!ok});if(!ok)throw Error(name);}
  try {
    await window.whugaArena.load(true,'/autoaim-court.mesh');
    const canvas=document.getElementById('field');
    function actor(slot,x,z,team,role=3){return {slot,role,team,x:x/.126+50,z:z/(8.6/60)+30,y:0,yaw:0,bodyYaw:0,
      roll:[0,0,0,0],groundY:0,eyeHeight:.48,bodyHeight:.62,bodyScale:2/3,online:true,respawn:0,hp:100,stance:'standing'};}
    const me=actor(0,-3,2,0),front=actor(1,0,2,1),ally=actor(2,-1,2,0,1);
    function state(players){return {me:0,world:{width:100,depth:60},center:{x:50,y:0,z:30,r:4},mode:'league',players,balls:[],impacts:[],structures:[]};}
    const pitch=5*Math.PI/180;
    function observe(players,look=0,narrow=false){return window.whugaArena.observeMain(canvas,state(players),look,pitch,narrow);}
    window.whugaArena.draw(canvas,state([me,front]),0,0,800,false,pitch);
    const initialSize=[canvas.width,canvas.height],before=window.whugaArena.pickMain(canvas,state([me,front]),0,pitch,false);
    const basic=observe([me,front]);details.front=basic;
    check('正面可见板提供观测',basic.armors.length===1);
    const a=basic.armors[0],p=a.points,c=basic.camera;
    check('板类型和颜色',a.number===3&&a.color==='blue'&&a.type==='small');
    check('四点顺序为左上右上右下左下',p.length===4&&p[0][0]<p[1][0]&&p[0][1]<p[3][1]&&p[1][1]<p[2][1]);
    check('小板暗面来自缩小后的外框',Math.abs(a.width-.19*.77)<1e-9&&Math.abs(a.height-.1364*.76)<1e-9);
    check('相机参数与640像素图像对应',c.width===640&&c.height===360&&c.cx===319.5&&c.cy===179.5&&c.fx===c.fy&&basic.pitch===0);
    check('投影与物理距离一致',Math.abs(a.width*c.fx/(p[1][0]-p[0][0])-(3-(.35+.012+.022+.0009)*(2/3)))<1e-9);
    check('观测不修改显示画布尺寸',canvas.width===initialSize[0]&&canvas.height===initialSize[1]);
    check('观测不泄漏车位或运动真值',Object.keys(a).sort().join(',')==='color,height,number,points,type,width');
    const after=window.whugaArena.pickMain(canvas,state([me,front]),0,pitch,false);
    check('原辅助选取结果保持一致',JSON.stringify(before)===JSON.stringify(after));
    check('友方不提供观测',observe([me,ally]).armors.length===0);
    check('友方车壳遮挡生效',observe([me,front,ally]).armors.length===0);
    check('视野后方不提供观测',observe([me,front],Math.PI).armors.length===0);
    check('离线目标不提供观测',observe([me,{...front,online:false}]).armors.length===0);
    check('阵亡目标不提供观测',observe([me,{...front,hp:0}]).armors.length===0);
    const wallMe=actor(0,-3,0,0),wallTarget=actor(1,0,0,1);
    check('墙后目标不提供观测',observe([wallMe,wallTarget]).armors.length===0);
    const side=observe([me,{...front,bodyYaw:Math.PI/2}]);details.side=side;
    check('侧板尺寸由实际几何计算',side.armors.length===1&&Math.abs(side.armors[0].width-(.35*2/3)*.77)<1e-9);
    for(const role of [1,3,4,7]) {
      const standing=observe([me,{...front,role}]);
      const lowered=observe([me,{...front,role,stance:'low',bodyHeight:.19*(2/3)}]);
      details['rigidRole'+role]={standing,lowered};
      check('岗位'+role+'站立和低姿均能看到板',standing.armors.length===1&&lowered.armors.length===1);
      const normal=standing.armors[0],low=lowered.armors[0];
      check('岗位'+role+'低姿物理宽高不变',Math.abs(normal.width-low.width)<1e-9&&Math.abs(normal.height-low.height)<1e-9);
      const expectedWidth=(role===1?.2773333333333333:role===4?.17:.19)*.77;
      const expectedHeight=(role===1?.1736:.1364)*.76;
      check('岗位'+role+'实际暗面米制尺寸正确',Math.abs(low.width-expectedWidth)<1e-9&&Math.abs(low.height-expectedHeight)<1e-9);
      const lowPixels=low.points[3][1]-low.points[0][1],normalPixels=normal.points[3][1]-normal.points[0][1];
      check('岗位'+role+'低姿只是降低安装位置',low.points[0][1]>normal.points[0][1]&&Math.abs(lowPixels-normalPixels)<1e-7);
    }
    const zoom=observe([me,front],0,true);
    check('窄视野相机内参独立变化',zoom.camera.fx>c.fx&&zoom.armors.length===1);
    const rotated=observe([me,{...front,bodyYaw:Math.PI/4}]);details.rotated=rotated;
    check('旋转时两块可见板独立提供',rotated.armors.length===2);
    const clipped=observe([me,actor(1,0,4.9,1)]);details.clipped=clipped;
    check('部分出屏的板不补全角点',clipped.diagnostics.rejected.clipped>0&&clipped.armors.every(a=>a.points.every(p=>p[0]>=0&&p[0]<c.width&&p[1]>=0&&p[1]<c.height)));
    const partial=observe([wallMe,actor(1,0,1.15,1)]);details.partial=partial;
    check('局部遮挡的角点不从真值补齐',partial.diagnostics.rejected.partial>0);
    // Preserve the original distance and the production visibility gates. The
    // smaller boards can legitimately lose their second face near the tiny-area
    // threshold; the target must still supply at least one reliable observation.
    canvas.width=640;canvas.height=220;canvas.style.width='640px';canvas.style.height='auto';
    const farMe=actor(0,-4,0,0),farTarget=actor(1,0,2.7,1),farYaw=Math.atan2(2.7,4);
    function pixelSweep(observer,target,look,opticalPitch) {
      const initial=window.whugaArena.observeMain(canvas,state([observer,target]),look,pitch+opticalPitch,false);
      const focal=initial.camera.fy,results=[];
      for(let iy=0;iy<10;iy++)for(let ix=0;ix<10;ix++) {
        const o=window.whugaArena.observeMain(canvas,state([observer,target]),
          look+(ix-4.5)*.1/focal,pitch+opticalPitch+(iy-4.5)*.1/focal,false);
        results.push({ix,iy,count:o.armors.length,rejected:o.diagnostics.rejected});
      }
      const pixelSizes=initial.armors.map(a=>({width:Math.hypot(a.points[1][0]-a.points[0][0],a.points[1][1]-a.points[0][1]),
        height:Math.hypot(a.points[3][0]-a.points[0][0],a.points[3][1]-a.points[0][1])}));
      return {results,camera:initial.camera,pixelSizes};
    }
    const farSweep=pixelSweep(farMe,farTarget,farYaw,-.037),sweep=farSweep.results;
    const expectedFar=o=>o.count===2 || o.count===1&&o.rejected.tooSmall===1&&o.rejected.partial===0&&o.rejected.clipped===0;
    details.smallPlateSweep={cases:sweep.length,twoPlateCases:sweep.filter(o=>o.count===2).length,
      singlePlateCases:sweep.filter(o=>o.count===1),failures:sweep.filter(o=>!expectedFar(o)),pixelSizes:farSweep.pixelSizes};
    check('原距离100种亚像素平移始终至少提供一块板',sweep.every(o=>o.count>=1&&o.count<=2));
    check('原距离第二块板仅允许因像素不足而拒绝',sweep.every(expectedFar));
    // Move both horizontal offsets to 75% while keeping the viewing azimuth.
    // This restores approximately the old boards' pixel footprint without
    // changing production area, edge-length or corner-visibility thresholds.
    const nearMe=actor(0,-3,0,0),nearTarget=actor(1,0,2.025,1);
    const nearPitch=-Math.atan2(.48-.485*.62,Math.hypot(3,2.025));
    const nearSweep=pixelSweep(nearMe,nearTarget,farYaw,nearPitch);
    details.equalPixelSweep={cases:nearSweep.results.length,forwardOffsetMetres:3,lateralOffsetMetres:2.025,
      twoPlateCases:nearSweep.results.filter(o=>o.count===2).length,
      failures:nearSweep.results.filter(o=>o.count!==2),pixelSizes:nearSweep.pixelSizes};
    check('接近旧板像素尺寸时100种亚像素平移均提供两块板',nearSweep.results.every(o=>o.count===2));
    const farHidden=window.whugaArena.observeMain(canvas,state([farMe,actor(1,0,0,1)]),0,pitch,false);
    check('小远板仍拒绝墙后目标',farHidden.armors.length===0);
    const farPartial=window.whugaArena.observeMain(canvas,state([farMe,actor(1,0,1.1,1)]),Math.atan2(1.1,4),pitch,false);
    details.smallPartial=farPartial;
    check('小远板仍拒绝真实角点遮挡',farPartial.diagnostics.rejected.partial>0);
    check('可见性容差明确为每轴一个像素',farPartial.diagnostics.cornerVisibility.maxOffsetPerAxisPixels===1);
    const message={pass:true,checks,details};document.getElementById('result').textContent=JSON.stringify(message,null,2);
    await fetch('/result',{method:'POST',body:JSON.stringify(message)});
  }catch(error){const message={pass:false,error:String(error),checks,details};document.getElementById('result').textContent=JSON.stringify(message,null,2);await fetch('/result',{method:'POST',body:JSON.stringify(message)});}
})();</script>`;
let report;
const server=http.createServer(async(req,res)=>{
  try{
    const url=new URL(req.url,'http://127.0.0.1');
    if(req.method==='POST'&&url.pathname==='/result'){
      const chunks=[];for await(const chunk of req){chunks.push(chunk);if(chunks.reduce((n,c)=>n+c.length,0)>131072)throw Error('Report too large');}
      report=JSON.parse(Buffer.concat(chunks).toString());console.log(JSON.stringify(report,null,2));res.end('ok');return;
    }
    if(req.method!=='GET'){res.writeHead(405);res.end();return;}
    let body,type='text/html; charset=utf-8';
    if(url.pathname==='/')body=html;
    else if(url.pathname==='/result'){body=JSON.stringify(report||{pending:true});type='application/json';}
    else if(url.pathname==='/autoaim-court.mesh'){body=court();type='application/octet-stream';}
    else if(url.pathname==='/bodies.json'){const reply=await fetch(new URL('/bodies.json',room));if(!reply.ok)throw Error('Model catalog unavailable');body=Buffer.from(await reply.arrayBuffer());type='application/json';}
    else if(['/arena-render.js','/venue-hall.js'].includes(url.pathname)){body=fs.readFileSync(path.join(web,url.pathname.slice(1)));type='application/javascript; charset=utf-8';}
    else{res.writeHead(404);res.end();return;}
    res.writeHead(200,{'Content-Type':type,'Cache-Control':'no-store'});res.end(body);
  }catch(error){res.writeHead(500);res.end(String(error));}
});
server.listen(port,'127.0.0.1',()=>console.log('Observation fixture: http://127.0.0.1:'+port+'/'));
