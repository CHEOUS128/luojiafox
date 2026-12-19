'use strict';
// Local reference-score rendering fixture. Every number below is a UI sample,
// not an algorithm result or measured hit probability. No room/input is used.
const http=require('node:http'),fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),port=Number(process.argv[2]||47837);
if(!Number.isInteger(port)||port<1024||port>65535)throw Error('Invalid local fixture port');
const source=fs.readFileSync(path.join(root,'web/index.html'),'utf8');
const markup=source.slice(source.indexOf('<div id="reticle"'),source.indexOf('<div id="objective"'));
const html=`<!doctype html><meta charset="utf-8"><title>准星界面检查</title><link rel="stylesheet" href="/style.css">
<style>body{display:block;background:#263532;color:#eee}#controls{position:fixed;left:20px;top:20px;z-index:20;display:flex;gap:8px;flex-wrap:wrap;max-width:90%}#controls button{font:16px sans-serif;padding:8px}#note{position:fixed;left:20px;bottom:16px}#result{position:fixed;right:20px;top:100px;font-size:12px;max-width:30%;max-height:70vh;overflow:auto;white-space:pre-wrap}#controls select{font:16px sans-serif}</style>
<div id="controls"><label>热量 <select id="heat"><option value="0">0%</option><option value="50">50%</option><option value="80">80%</option><option value="95">95%</option><option value="100">100%等待</option></select></label><label>命中参考状态 <select id="quality"><option value="valid">有效参考示例85%</option><option value="low">低参考示例20%</option><option value="high">高参考示例100%</option><option value="zero">有效零分示例0%</option><option value="invalid">无效结果</option><option value="missing">缺少参考分</option><option value="wrong-kind">错误分数类型</option><option value="confirming">正在确认</option><option value="lost">失锁</option><option value="stale">过期</option><option value="offline">断线</option><option value="paused">暂停结果，过期自清</option><option value="disabled">关闭自瞄</option></select></label><label>自瞄说明 <select id="status"><option value="normal">正常说明</option><option value="long">长说明换行</option><option value="hidden">隐藏说明</option></select></label><button id="reset">立即清空参考</button><button id="session">更换会话</button></div>
${markup}<pre id="result"></pre><p id="note">命中参考界面样例，非算法或命中率成绩；此页不发弹、不占席位。正常状态模拟持续新结果，暂停结果约201毫秒后自清。</p>
<script src="/reticle-hud.js"></script><script>
const widget=WhugaReticleHud.create(document.getElementById('reticle-telemetry'));
let lastUpdate=null,manualReset=false,session=1;
const rect=e=>{const r=e.getBoundingClientRect();return {left:r.left,top:r.top,right:r.right,bottom:r.bottom,width:r.width,height:r.height};};
function auditLayout(){
const selectors=['.heat-side.left','.heat-side.right','[data-reticle-heat-text]','[data-reticle-wait]','#assist-status','[data-reticle-quality-caption]','[data-reticle-probability]','.quality-track'];
const elements=selectors.map(selector=>({selector,e:document.querySelector(selector)})).filter(({e})=>e&&!e.hidden&&getComputedStyle(e).display!=='none');
const parts=elements.map(({selector,e})=>({selector,...rect(e)}));
const overlap=(a,b)=>Math.min(a.right,b.right)-Math.max(a.left,b.left)>.5&&Math.min(a.bottom,b.bottom)-Math.max(a.top,b.top)>.5;
const overlaps=[];for(let i=0;i<parts.length;i++)for(let j=i+1;j<parts.length;j++)if(overlap(parts[i],parts[j]))overlaps.push([parts[i].selector,parts[j].selector]);
const center=rect(document.getElementById('reticle')),clear={left:center.left-20,right:center.left+20,top:center.top-20,bottom:center.top+20};
return {viewport:[innerWidth,innerHeight],parts,overlaps,centerBlockedBy:parts.filter(p=>overlap(p,clear)).map(p=>p.selector),pointerEvents:getComputedStyle(document.getElementById('reticle-telemetry')).pointerEvents};}
function update(force=false){const heat=+document.getElementById('heat').value,mode=document.getElementById('quality').value,status=document.getElementById('status').value;
const statusText=document.getElementById('assist-status');statusText.hidden=mode==='disabled'||status==='hidden';
statusText.textContent=status==='long'?'自瞄 · 正在重新确认目标，请继续保持画面可见，可手动转头寻找':'自瞄 · '+(mode==='lost'?'寻找目标 · 可手动转头':mode==='confirming'?'正在确认':'预测跟随');
document.getElementById('reticle').classList.toggle('plate-lock',!['lost','confirming','disabled'].includes(mode));
const score=mode==='low'?.2:mode==='high'?1:mode==='zero'?0:.85;
if(!manualReset&&(mode!=='paused'||force))lastUpdate=widget.update({player:{heat:heat*1.2,heatLimit:120,fireWaitReason:heat===100?'heat':'ready'},
quality:{valid:mode!=='invalid',scoreKind:mode==='wrong-kind'?'other-score':'aim-reference-v1',referenceScore:mode==='missing'?null:score,
 features:[0,0,0,mode==='stale'?.25:0],calibrated:false,probability:null,profileId:'',reason:'calibration_rejected'},
assist:mode!=='disabled',tracking:!['lost','confirming'].includes(mode),offline:mode==='offline',qualityAgeMs:mode==='stale'?250:0,referenceSession:'ui-'+session});
requestAnimationFrame(()=>{const layout=auditLayout(),visible={text:document.querySelector('[data-reticle-probability]').textContent,
caption:document.querySelector('[data-reticle-quality-caption]').textContent,bar:document.querySelector('[data-reticle-probability-bar]').style.width};
document.getElementById('result').textContent=JSON.stringify({sampleOnly:true,lastUpdate,visible,layout},null,2);document.body.dataset.layoutPass=String(!layout.overlaps.length&&!layout.centerBlockedBy.length&&layout.pointerEvents==='none');});}
function change(){manualReset=false;update(true);}
document.getElementById('heat').onchange=change;document.getElementById('quality').onchange=change;document.getElementById('status').onchange=change;
document.getElementById('reset').onclick=()=>{manualReset=true;widget.resetReference();update();};
document.getElementById('session').onclick=()=>{session++;widget.resetReference();manualReset=false;update(true);};
window.addEventListener('resize',()=>update());setInterval(()=>update(),33);update(true);
</script>`;
http.createServer((req,res)=>{const pathname=new URL(req.url,'http://localhost').pathname;
if(pathname==='/'){res.setHeader('Content-Type','text/html; charset=utf-8');res.end(html);return;}
const files={'/style.css':'style.css','/reticle-hud.js':'reticle-hud.js'};
if(!files[pathname]){res.writeHead(404);res.end();return;}
res.setHeader('Content-Type',pathname.endsWith('.js')?'application/javascript':'text/css');
res.end(fs.readFileSync(path.join(root,'web',files[pathname])));
}).listen(port,'127.0.0.1',()=>console.log('Local HUD fixture http://127.0.0.1:'+port+'/'));
