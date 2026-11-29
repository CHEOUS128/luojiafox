'use strict';
// Local rendering fixture. The percentage below is a UI sample, never a
// measured algorithm result. Does not join rooms or send game input.
const http=require('node:http'),fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),port=Number(process.argv[2]||47837);
if(!Number.isInteger(port)||port<1024||port>65535)throw Error('Invalid local fixture port');
const source=fs.readFileSync(path.join(root,'web/index.html'),'utf8');
const markup=source.slice(source.indexOf('<div id="reticle"'),source.indexOf('<div id="objective"'));
const html=`<!doctype html><meta charset="utf-8"><title>准星界面检查</title><link rel="stylesheet" href="/style.css">
<style>body{display:block;background:#263532;color:#eee}#controls{position:fixed;left:20px;top:20px;z-index:20;display:flex;gap:8px;flex-wrap:wrap;max-width:90%}#controls button{font:16px sans-serif;padding:8px}#note{position:fixed;left:20px;bottom:16px}#result{position:fixed;right:20px;top:100px;font-size:12px;max-width:30%;max-height:70vh;overflow:auto;white-space:pre-wrap}#controls select{font:16px sans-serif}</style>
<div id="controls"><label>热量 <select id="heat"><option value="0">0%</option><option value="50">50%</option><option value="80">80%</option><option value="95">95%</option><option value="100">100%等待</option></select></label><label>可靠率状态 <select id="quality"><option value="calibrated">已标定示例78%</option><option value="low">已标定低端示例</option><option value="high">已标定高端示例</option><option value="uncalibrated">未标定</option><option value="input-profile">输入版本未标定</option><option value="ambiguous">运动依据不足</option><option value="unsupported">样本不足</option><option value="lost">失锁</option><option value="stale">过期</option><option value="disabled">关闭自瞄</option></select></label><label>自瞄说明 <select id="status"><option value="normal">正常说明</option><option value="long">长说明换行</option><option value="hidden">隐藏说明</option></select></label></div>
${markup}<pre id="result"></pre><p id="note">界面示例数值，非算法成绩；此页不发弹、不占房间席位。</p>
<script src="/reticle-hud.js"></script><script>
const widget=WhugaReticleHud.create(document.getElementById('reticle-telemetry'));
const rect=e=>{const r=e.getBoundingClientRect();return {left:r.left,top:r.top,right:r.right,bottom:r.bottom,width:r.width,height:r.height};};
function auditLayout(){
const selectors=['.heat-side.left','.heat-side.right','[data-reticle-heat-text]','[data-reticle-wait]','#assist-status','[data-reticle-quality-caption]','[data-reticle-probability]','.quality-track'];
const elements=selectors.map(selector=>({selector,e:document.querySelector(selector)})).filter(({e})=>e&&!e.hidden&&getComputedStyle(e).display!=='none');
const parts=elements.map(({selector,e})=>({selector,...rect(e)}));
const overlap=(a,b)=>Math.min(a.right,b.right)-Math.max(a.left,b.left)>.5&&Math.min(a.bottom,b.bottom)-Math.max(a.top,b.top)>.5;
const overlaps=[];for(let i=0;i<parts.length;i++)for(let j=i+1;j<parts.length;j++)if(overlap(parts[i],parts[j]))overlaps.push([parts[i].selector,parts[j].selector]);
const center=rect(document.getElementById('reticle')),clear={left:center.left-20,right:center.left+20,top:center.top-20,bottom:center.top+20};
return {viewport:[innerWidth,innerHeight],parts,overlaps,centerBlockedBy:parts.filter(p=>overlap(p,clear)).map(p=>p.selector),pointerEvents:getComputedStyle(document.getElementById('reticle-telemetry')).pointerEvents};}
function update(){const heat=+document.getElementById('heat').value,mode=document.getElementById('quality').value,status=document.getElementById('status').value;
const statusText=document.getElementById('assist-status');statusText.hidden=mode==='disabled'||status==='hidden';
statusText.textContent=status==='long'?'自瞄 · 正在重新确认目标，请继续保持画面可见，可手动转头寻找':'自瞄 · '+(mode==='lost'?'寻找目标 · 可手动转头':'预测跟随');
document.getElementById('reticle').classList.toggle('plate-lock',mode!=='lost'&&mode!=='disabled');
const calibrated=['calibrated','low','high'].includes(mode),reason=({'input-profile':'outside_input_profile',ambiguous:'ambiguous_motion',unsupported:'insufficient_calibration_support'})[mode];
const view=widget.update({player:{heat:heat*1.2,heatLimit:120,fireWaitReason:heat===100?'heat':'ready'},
quality:{valid:true,calibrated,reason,probability:mode==='low'?.004950495:mode==='high'?.995049505:.78,profileId:'ui-example-only'},
assist:mode!=='disabled',tracking:mode!=='lost',qualityAgeMs:mode==='stale'?250:20});
requestAnimationFrame(()=>{const layout=auditLayout();document.getElementById('result').textContent=JSON.stringify({view,layout},null,2);document.body.dataset.layoutPass=String(!layout.overlaps.length&&!layout.centerBlockedBy.length&&layout.pointerEvents==='none');});}
document.getElementById('heat').onchange=update;document.getElementById('quality').onchange=update;document.getElementById('status').onchange=update;window.addEventListener('resize',update);update();
</script>`;
http.createServer((req,res)=>{const pathname=new URL(req.url,'http://localhost').pathname;
if(pathname==='/'){res.setHeader('Content-Type','text/html; charset=utf-8');res.end(html);return;}
const files={'/style.css':'style.css','/reticle-hud.js':'reticle-hud.js'};
if(!files[pathname]){res.writeHead(404);res.end();return;}
res.setHeader('Content-Type',pathname.endsWith('.js')?'application/javascript':'text/css');
res.end(fs.readFileSync(path.join(root,'web',files[pathname])));
}).listen(port,'127.0.0.1',()=>console.log('Local HUD fixture http://127.0.0.1:'+port+'/'));
