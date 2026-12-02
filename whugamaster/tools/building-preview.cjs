'use strict';
// Asset-only pose evidence. No game/worker/projectile is started.
const fs=require('node:fs'),path=require('node:path'),G=require('./building-glb.cjs');
const opt=(k,d)=>process.argv.find(x=>x.startsWith('--'+k+'='))?.slice(k.length+3)??d;
const asset=JSON.parse(fs.readFileSync(opt('asset',path.resolve(__dirname,'../arena/buildings-v1.json')),'utf8'));
const output=path.resolve(opt('output',path.join(process.env.TEMP||process.cwd(),'whuga-building-final-review')));fs.mkdirSync(output,{recursive:true});
const T=v=>{const m=G.I.slice();for(let i=0;i<3;i++)m[i+12]=v[i];return m;};
function rotate(axis,pivot,angle){const [x,y,z]=G.unit(axis),c=Math.cos(angle),s=Math.sin(angle),t=1-c,R=[t*x*x+c,t*x*y+s*z,t*x*z-s*y,0,t*x*y-s*z,t*y*y+c,t*y*z+s*x,0,t*x*z+s*y,t*y*z-s*x,t*z*z+c,0,0,0,0,1];return G.mul(G.mul(T(pivot),R),T(G.scale(pivot,-1)));}
function pose(b,p,opened,phase,detector){let m=G.I;if(p.motionGroup==='baseArmor')m=T(G.scale(p.motion.translation,opened));if(p.motionGroup==='outpostRotor')m=rotate(b.motionGroups.outpostRotor.axis,b.motionGroups.outpostRotor.pivot,phase);if(p.motionGroup==='dartSlide')m=T([0,0,detector]);return G.mul(G.mul(T(b.origin),m),p.bindMatrix);}
const palette=[[255,55,55],[30,220,70],[40,115,255],[255,170,20],[220,30,240],[0,220,225],[250,245,40],[120,255,120]];
const evidence=[];
for(const opened of [0,1]){
 const n=asset.buildings.reduce((a,b)=>a+b.parts.reduce((s,p)=>s+p.faces.length,0),0),buf=Buffer.alloc(24+n*3*20+4),labels=[],states=[];buf.write('RMUF27V1');for(const o of [8,12])buf.writeUInt32LE(n*3,o);buf.writeUInt32LE(1,16);buf.writeUInt32LE(1,20);let vertex=0;
 for(const b of asset.buildings){const state={id:b.id,parts:[]};for(const p of b.parts){const m=pose(b,p,opened,0,0);state.parts.push({id:p.id,matrix:m,visible:true,solid:p.solid,damageable:b.surfaces.some(s=>s.partId===p.id&&s.kind.startsWith('armor'))});const marks=new Map;b.surfaces.forEach((s,i)=>{if(s.partId!==p.id)return;for(const f of s.faceIndices)marks.set(f,i);const center=s.corners.length===4?G.scale(s.corners.reduce((a,p)=>G.add(a,p),[0,0,0]),.25):s.center;if(center)labels.push({id:b.id+'/'+s.id,text:(i+1)+': '+s.id,position:G.point(m,center),normal:G.unit(G.vector(m,s.normal)),color:palette[i%palette.length]});});for(let f=0;f<p.faces.length;f++)for(const k of p.faces[f]){const q=G.point(m,p.vertices[k]),color=marks.has(f)&&opt('mark','true')==='true'?palette[marks.get(f)%palette.length]:p.colors[k];const o=24+vertex*16;for(let a=0;a<3;a++){buf.writeInt16LE(Math.round(q[a]*1024),o+2*a);buf[o+8+a]=color[a];}buf.writeUInt32LE(vertex,24+n*3*16+vertex*4);vertex++;}}states.push(state);}
 buf.fill(255,buf.length-4);const file=path.join(output,opened?'armor-open.mesh':'armor-closed.mesh');fs.writeFileSync(file,buf);fs.writeFileSync(file+'.labels.json',JSON.stringify(labels));evidence.push({opened,file,states});
}
fs.writeFileSync(path.join(output,'poses.json'),JSON.stringify({schema:'whuga-building-asset-only-preview-v1',asset:opt('asset',null),source:asset.source,newProjectileEmissions:0,evidence},null,2));console.log(output);
module.exports={pose,rotate};
