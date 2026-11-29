'use strict';
// Local rendering fixture. The percentage below is a UI sample, never a
// measured algorithm result. Does not join rooms or send game input.
const http=require('node:http'),fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),port=Number(process.argv[2]||47837);
if(!Number.isInteger(port)||port<1024||port>65535)throw Error('Invalid local fixture port');
const source=fs.readFileSync(path.join(root,'web/index.html'),'utf8');
const markup=source.slice(source.indexOf('<div id="reticle"'),source.indexOf('<div id="objective"'));
const html=`<!doctype html><meta charset="utf-8"><title>准星界面检查</title><link rel="stylesheet" href="/style.css">
<style>body{display:block;background:#263532;color:#eee}#controls{position:fixed;left:20px;top:20px;z-index:20;display:flex;gap:8px;flex-wrap:wrap;max-width:90%}#controls button{font:16px sans-serif;padding:8px}#note{position:fixed;left:20px;bottom:16px}#result{position:fixed;right:20px;top:80px;font-size:14px;max-width:38%;white-space:pre-wrap}#controls select{font:16px sans-serif}</style>
<div id="controls"><label>热量 <select id="heat"><option value="0">0%</option><option value="50">50%</option><option value="80">80%</option><option value="95">95%</option><option value="100">100%等待</option></select></label><label>可靠率状态 <select id="quality"><option value="calibrated">已标定示例78%</option><option value="uncalibrated">未标定</option><option value="lost">失锁</option><option value="stale">过期</option><option value="disabled">关闭自瞄</option></select></label></div>
${markup}<pre id="result"></pre><p id="note">界面示例数值，非算法成绩；此页不发弹、不占房间席位。</p>
<script src="/reticle-hud.js"></script><script>
const widget=WhugaReticleHud.create(document.getElementById('reticle-telemetry'));
function update(){const heat=+document.getElementById('heat').value,mode=document.getElementById('quality').value;
const view=widget.update({player:{heat:heat*1.2,heatLimit:120,fireWaitReason:heat===100?'heat':'ready'},
quality:{valid:true,calibrated:mode==='calibrated',probability:.78,profileId:'ui-example-only'},
assist:mode!=='disabled',tracking:mode!=='lost',qualityAgeMs:mode==='stale'?250:20});
document.getElementById('result').textContent=JSON.stringify(view,null,2);}
document.getElementById('heat').onchange=update;document.getElementById('quality').onchange=update;update();
</script>`;
http.createServer((req,res)=>{const pathname=new URL(req.url,'http://localhost').pathname;
if(pathname==='/'){res.setHeader('Content-Type','text/html; charset=utf-8');res.end(html);return;}
const files={'/style.css':'style.css','/reticle-hud.js':'reticle-hud.js'};
if(!files[pathname]){res.writeHead(404);res.end();return;}
res.setHeader('Content-Type',pathname.endsWith('.js')?'application/javascript':'text/css');
res.end(fs.readFileSync(path.join(root,'web',files[pathname])));
}).listen(port,'127.0.0.1',()=>console.log('Local HUD fixture http://127.0.0.1:'+port+'/'));
