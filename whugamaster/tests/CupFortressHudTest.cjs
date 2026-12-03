'use strict';
// UI-only replay of actual-terrain state records. No room or aim worker starts.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {chromium}=require('playwright');
const root=path.resolve(__dirname,'..'),[input,out]=process.argv.slice(2).map(x=>path.resolve(x));
const states=JSON.parse(fs.readFileSync(input)).records;
async function main(){
 fs.mkdirSync(out,{recursive:true});const browser=await chromium.launch({channel:'msedge',headless:true});
 const results=[];
 try{for(const viewport of [{width:1920,height:1080},{width:1280,height:720}]){
  const page=await browser.newPage({viewport});
  await page.setContent(fs.readFileSync(path.join(root,'web/index.html'),'utf8').replace(/<script\b[^>]*>[\s\S]*?<\/script>/gi,'').replace(/<link\b[^>]*>/gi,''));
  await page.addStyleTag({content:fs.readFileSync(path.join(root,'web/style.css'),'utf8')});
  await page.evaluate(()=>{window.whugaKeys={label:x=>x==='jump'?'空格':x==='crouch'?'C':x};window.WhugaReticleHud={heatColor:()=> '#fff'};document.getElementById('lobby').hidden=true;document.getElementById('match').hidden=false;});
  await page.addScriptTag({path:path.join(root,'web/match-hud.js')});
  for(const name of ['before-three-minutes','teammate-retains-outpost-counting','teammate-retains-outpost-opens-base','solo-temporary-outpost-expires']){
   const record=states.find(x=>x.scenario===name);assert.ok(record,name);
   const result=await page.evaluate(s=>{
    const p=s.players.find(x=>x.slot===s.me),other=s.players.find(x=>x.team!==p.team);
    window.matchHud.update({state:s,player:p,other,others:[],view:null,offline:false,peerVisible:false,peerLarge:false,info:{},hint:'',flash:false,narrowMain:false});
    const el=id=>document.getElementById(id),r=e=>{const a=e.getBoundingClientRect();return {left:a.left,right:a.right,top:a.top,bottom:a.bottom};};
    const overlap=(a,b)=>Math.min(a.right,b.right)>Math.max(a.left,b.left)&&Math.min(a.bottom,b.bottom)>Math.max(a.top,b.top);
    const collisions=[];for(const side of ['red','blue']){const label=el(side+'-base-state').parentElement,hp=el(side+'-base-hp');if(overlap(r(label),r(hp)))collisions.push(side+' base label/hp');}
    return {objective:el('objective').textContent,base:el('blue-base-state').textContent,collisions};
   },record.state);
   assert.deepEqual(result.collisions,[]);
   if(name==='before-three-minutes')assert.match(result.objective,/敌方堡垒.*3分钟.*1 秒/);
   if(name==='teammate-retains-outpost-counting')assert.match(result.objective,/敌方堡垒.*9.9 \/ 10 秒/);
   if(name==='teammate-retains-outpost-opens-base'){assert.match(result.objective,/基地已开甲/);assert.match(result.base,/已开甲.*防御解除/);}
   if(name==='solo-temporary-outpost-expires')assert.match(result.objective,/需先控制敌方前哨阵地/);
   results.push({viewport,scenario:name,...result});
   await page.screenshot({path:path.join(out,`${viewport.width}-${name}.png`)});
  }
  await page.close();
 }}finally{await browser.close();}
 fs.writeFileSync(path.join(out,'hud-result.json'),JSON.stringify({passed:true,samples:results.length,source:'real terrain fixture states; layout replay only; not native F11',newProjectileEmissions:0,results},null,2)+'\n');
 console.log(JSON.stringify({passed:true,samples:results.length,newProjectileEmissions:0}));
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
