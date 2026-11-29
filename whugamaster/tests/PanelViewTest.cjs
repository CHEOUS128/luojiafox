'use strict';
// Optional browser regression. Start a local league room, then pass its URL.
// Uses only rendered game-model IDs. Does not join or change the running match.
const {chromium}=require('playwright');
const assert=require('node:assert/strict');
const room=new URL(process.argv[2] || 'http://127.0.0.1:47826');
if (!['localhost','127.0.0.1','[::1]'].includes(room.hostname))throw Error('Use a local game room.');
const pageHtml='<canvas id="field" style="width:800px;height:450px"></canvas><script src="/venue-hall.js"></script><script src="/arena-render.js"></script>';

// Synthetic RMUF27V1 fixture: a floor and one zero-thickness vertical game wall, in metres.
function court(){
  const points=[[-6,0,-4],[6,0,-4],[6,0,4],[-6,0,4],[-1,0,-.85],[-1,1.5,-.85],[-1,1.5,.85],[-1,0,.85]];
  const indices=[0,1,2,0,2,3,4,5,6,4,6,7], b=Buffer.alloc(24+16*points.length+indices.length*4+4);
  b.write('RMUF27V1');[points.length,indices.length,1,1].forEach((v,i)=>b.writeUInt32LE(v,8+4*i));
  points.forEach((p,i)=>{const j=24+16*i;p.forEach((v,k)=>b.writeInt16LE(Math.round(v*1024),j+2*k));b.fill(170,j+8,j+12);});
  indices.forEach((v,i)=>b.writeUInt32LE(v,24+16*points.length+4*i));b.fill(255,b.length-4);return b;
}
async function main(){
  const browser=await chromium.launch({channel:'msedge',args:['--no-proxy-server','--enable-unsafe-swiftshader']});
  try {
    for(const synthetic of [true,false]){
      const page=await browser.newPage({viewport:{width:1000,height:600}});
      await page.route('**/panel-view-check',r=>r.fulfill({contentType:'text/html',body:pageHtml}));
      if(synthetic)await page.route('**/arena/league.mesh',r=>r.fulfill({contentType:'application/octet-stream',body:court()}));
      await page.goto(new URL('/panel-view-check',room).href);
      const result=await page.evaluate(async fixture=>{
        await window.whugaArena.load(true);
        const canvas=document.querySelector('#field'), log={};
        function actor(slot,x,z,team,role=3){
          return {slot,role,team,x:x/.126+50,z:z/(8.6/60)+30,y:0,yaw:0,bodyYaw:0,roll:[0,0,0,0],
            groundY:0,eyeHeight:.48,bodyHeight:.62,bodyScale:2/3,online:true,respawn:0,hp:100,stance:'standing'};
        }
        // Count the picking pass alone; normal colour rendering still runs on every changed state.
        const counts={drawElements:0,drawArrays:0,readPixels:0};
        for(const method of Object.keys(counts)){
          const fn=WebGL2RenderingContext.prototype[method];
          WebGL2RenderingContext.prototype[method]=function(...args){counts[method]++;return fn.apply(this,args);};
        }
        let last;
        function view(players,look=0,narrow=false){
          const state={me:0,world:{width:100,depth:60},center:{x:50,y:0,z:30,r:4},mode:'league',players,balls:[],impacts:[]};
          const pitch=5*Math.PI/180;
          window.whugaArena.draw(canvas,state,0,look,800,narrow,pitch);
          const before={...counts},hit=window.whugaArena.pickMain(canvas,state,look,pitch,narrow);
          last=Object.fromEntries(Object.keys(counts).map(k=>[k,counts[k]-before[k]]));
          return hit?Math.floor((hit.id-1)/4):null;
        }
        if(fixture){
          const me=actor(0,-3,2,0), front=actor(1,0,2,1),far=actor(2,1,2.8,1),ally=actor(3,-1,2,0,1);
          log.front=view([me,front]);log.nearest=view([me,front,far]);log.friend=view([me,ally]);
          log.block=view([me,front,ally]);log.unblocked=view([me,front,{...ally,z:ally.z+18}]);
          log.cachedVenue=last.drawElements===0 && last.drawArrays>0;
          log.behind=view([me,front],Math.PI);log.outsideSkipsGPU=last.readPixels===0 && last.drawArrays===0 && last.drawElements===0;
          const edge=actor(1,0,4.55,1);log.wide=view([me,edge]);log.narrow=view([me,edge],0,true);
          const wme=actor(0,-3,0,0), hidden=actor(1,0,0,1), around=actor(2,.5,1.8,1);
          log.wall=view([wme,hidden]);log.wallAgain=view([wme,{...hidden,x:hidden.x+.1}]);
          log.wallSkipsGPU=last.readPixels===0 && last.drawArrays===0 && last.drawElements===0;
          log.around=view([wme,hidden,around]);
          log.moved=view([me,front]);
          log.dead=view([me,{...front,hp:0}]);log.offline=view([me,{...front,online:false}]);
        }else{
          const me=actor(0,-3.80,-2,0), front=actor(1,-2.9,-2,1);
          log.close=view([me,front]);log.away=view([me,front],Math.PI);
        }return log;
      },synthetic);
      console.log(synthetic?'Game GPU with test wall':'Official league mesh',result);
      if(synthetic)assert.deepEqual(result,{front:1,nearest:1,friend:null,block:null,unblocked:1,cachedVenue:true,behind:null,outsideSkipsGPU:true,wide:1,narrow:null,wall:null,wallAgain:null,wallSkipsGPU:true,around:2,moved:1,dead:null,offline:null});
      else assert.deepEqual(result,{close:1,away:null});
      await page.close();
    }
  }finally{await browser.close();}
}
main().catch(e=>{console.error(e);process.exitCode=1;});
