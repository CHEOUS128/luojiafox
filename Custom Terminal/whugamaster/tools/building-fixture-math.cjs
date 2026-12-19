'use strict';
const G=require('./building-glb.cjs');
const translate=v=>{const m=G.I.slice();for(let i=0;i<3;i++)m[12+i]=v[i];return m;};
function rotate(axis,pivot,angle){const [x,y,z]=G.unit(axis),c=Math.cos(angle),s=Math.sin(angle),t=1-c,R=[t*x*x+c,t*x*y+s*z,t*x*z-s*y,0,t*x*y-s*z,t*y*y+c,t*y*z+s*x,0,t*x*z+s*y,t*y*z-s*x,t*z*z+c,0,0,0,0,1];return G.mul(G.mul(translate(pivot),R),translate(G.scale(pivot,-1)));}
function partMatrix(b,p,{open=0,phase=0,slide=0}={}){let m=G.I;if(p.motionGroup==='baseArmor')m=translate(G.scale(p.motion.translation,open));if(p.motionGroup==='outpostRotor')m=rotate(b.motionGroups.outpostRotor.axis,b.motionGroups.outpostRotor.pivot,phase);if(p.motionGroup==='dartSlide')m=translate([0,0,slide]);return G.mul(G.mul(translate(b.origin),m),p.bindMatrix);}
function structures(asset,options={}){return asset.buildings.map(b=>({id:b.id,kind:b.kind,home:b.home,team:b.home,hp:b.kind==='base'?10000:1000,maxHp:b.kind==='base'?10000:1000,protected:false,alive:true,parts:b.parts.map(p=>({id:p.id,matrix:partMatrix(b,p,options),visible:true,solid:p.solid,damageable:b.surfaces.some(s=>s.partId===p.id&&s.kind.startsWith('armor'))})),boxes:[]}));}
module.exports={partMatrix,structures};
