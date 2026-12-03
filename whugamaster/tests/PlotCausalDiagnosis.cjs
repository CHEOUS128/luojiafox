'use strict';
// Dependency-free static plot of already-recorded traces; no simulation or RPC.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const out=path.join(__dirname,'../开发记录/自瞄总评_20261202/audit/closed-loop-diagnosis');
const data=JSON.parse(fs.readFileSync(path.join(out,'time-series.json'))),views=JSON.parse(fs.readFileSync(path.join(out,'view-series.json')));
const xml=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[c]));
const campaign='association-health-uniform-fixed-exploration',variants=['pixel','pixel-mahal'],colors=['#0069ad','#c94611'];
for(const scene of ['target-reversal-5m','static-5m']){
 const a=data.filter(r=>r.campaign===campaign&&r.scene===scene&&variants.includes(r.variant)),b=views.filter(r=>r.campaign===campaign&&r.scene===scene&&variants.includes(r.variant));
 assert.ok(a.length&&b.length);assert.equal(new Set(a.map(x=>x.seed)).size,1);
 const panels=[{name:'Recorded camera yaw (degrees)',key:'yawDeg',rows:b,time:'time'},
  {name:'Estimated center horizontal error (m, only eligible frames)',key:'centerHorizontalError',rows:a,time:'captureTime'},
  {name:'Estimated absolute turn rate (rad/s); true body turn rate = 0',key:'estimatedTurnAbs',rows:a,time:'captureTime'},
  {name:'Output controlEligible (1 = allowed, not proven accurate)',key:'eligible',rows:a,time:'captureTime'}];
 const W=1180,H=860,L=95,R=35,T=115,plotW=W-L-R,ph=140,gap=36,xmax=Math.max(...a.map(r=>r.captureTime));
 const doc=[`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" width="${W}" height="${H}">`,
 '<rect width="100%" height="100%" fill="white"/>','<g font-family="Segoe UI, Microsoft YaHei, sans-serif" fill="#17212b">',
 `<text x="30" y="31" font-size="21" font-weight="600">${xml(scene)}: noisy-corner closed-loop trace</text>`,
 `<text x="30" y="56" font-size="14">Recorded seed ${a[0].seed}; 0.5 px noise; no new shots; capture-time axes; dependent samples</text>`];
 variants.forEach((v,i)=>doc.push(`<path d="M ${32+i*230} 83 h 40" stroke="${colors[i]}" stroke-width="2"/><text x="${82+i*230}" y="88" font-size="14">${v}</text>`));
 panels.forEach((p,j)=>{
  const top=T+j*(ph+gap),raw=p.rows.map(r=>r[p.key]).filter(v=>v!==null&&v!==undefined).map(Number);assert.ok(raw.every(Number.isFinite));
  let lo=Math.min(0,...raw),hi=Math.max(0,...raw);if(p.key==='eligible'){lo=-.1;hi=1.1;}else{const pad=Math.max(.01,(hi-lo)*.08);lo-=pad;hi+=pad;}
  const X=t=>L+t/xmax*plotW,Y=y=>top+ph-(y-lo)/(hi-lo)*ph;
  doc.push(`<text x="${L}" y="${top-9}" font-size="14" font-weight="600">${xml(p.name)}</text>`);
  for(let k=0;k<=4;k++){const y=lo+(hi-lo)*k/4;doc.push(`<path d="M${L} ${Y(y)}h${plotW}" stroke="#dde2e8"/><text x="${L-9}" y="${Y(y)+4}" text-anchor="end" font-size="11">${y.toFixed(p.key==='yawDeg'?1:2)}</text>`);}
  for(let t=0;t<=xmax;t+=2){doc.push(`<path d="M${X(t)} ${top}v${ph}" stroke="#edf0f3"/><text x="${X(t)}" y="${top+ph+15}" text-anchor="middle" font-size="11">${t}</text>`);}
  variants.forEach((v,i)=>{let d='',gapBefore=true;for(const r of p.rows.filter(x=>x.variant===v)){const val=r[p.key];if(val===null||val===undefined){gapBefore=true;continue;}d+=`${gapBefore?'M':'L'}${X(r[p.time]).toFixed(2)},${Y(Number(val)).toFixed(2)} `;gapBefore=false;}
   doc.push(`<path d="${d.trim()}" fill="none" stroke="${colors[i]}" stroke-width="1.5" opacity=".88"${i?' stroke-dasharray="4 1"':''}/>`);});
 });
 doc.push(`<text x="${L+plotW/2}" y="${H-25}" text-anchor="middle" font-size="13">Recorded capture time (s); view sampled at 15 Hz, not 120 Hz control jerk</text></g></svg>`);
 const file=path.join(out,scene+'-noisy-trace.svg');fs.writeFileSync(file,doc.join('\n')+'\n');console.log(file);
}
