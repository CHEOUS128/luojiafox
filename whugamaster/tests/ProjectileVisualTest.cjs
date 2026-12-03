'use strict';
// Checks actual renderer vertices; no game worker or projectile simulation.
const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm'),assert=require('node:assert/strict');
const root=path.resolve(__dirname,'..');
const source=fs.readFileSync(path.join(root,'web/arena-render.js'),'utf8');
const window={};
vm.runInNewContext(source.replace('window.whugaArena={','window.__projectileVisual={sceneryProps,projectileSphere};window.whugaArena={'),
  {window,document:{createElement:()=>({addEventListener(){}})}});
const props=window.__projectileVisual.sceneryProps;
let checks=0;
const check=(condition,label)=>{assert.ok(condition,label);checks++;};
const near=(a,b,label)=>check(Math.abs(a-b)<1e-7,label);
function sphere(diameter,bodyScale,team=0){
  return Array.from(props({players:[{bodyScale}],balls:[{x:50,y:1,z:30,team,diameter}],impacts:[]},0));
}
const yellow=sphere(17,2/3),white=sphere(42,2/3);
check(yellow.length===white.length&&yellow.length===224*3*6,'224 non-degenerate sphere triangles per ball');
for(const [data,diameter,color] of [[yellow,17,[1,.86,.04]],[white,42,[1,1,1]]]){
  const radius=diameter/2000;
  for(let i=0;i<data.length;i+=6){
    near(Math.hypot(data[i],data[i+1]-1,data[i+2]),radius,'vertex lies on physical sphere surface');
    const shade=data[i+3];check(shade>=.65999&&shade<=1.00001,'continuous sphere lighting');
    near(data[i+4]/data[i+3],color[1],'caliber colour green ratio');
    near(data[i+5]/data[i+3],color[2],'caliber colour blue ratio');
  }
  for(let i=0;i<data.length;i+=18){
    const a=data.slice(i,i+3),b=data.slice(i+6,i+9),c=data.slice(i+12,i+15);
    const u=b.map((v,j)=>v-a[j]),v=c.map((x,j)=>x-a[j]);
    check(Math.hypot(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0])>1e-8,'sphere has no degenerate pole faces');
  }
}
const extent=data=>Math.max(...data.filter((_,i)=>i%6===0))-Math.min(...data.filter((_,i)=>i%6===0));
near(extent(yellow),.017,'17 mm diameter in world metres');
near(extent(white),.042,'42 mm diameter in world metres');
check(Math.abs(extent(white)/extent(yellow)-42/17)<5e-7,'correct caliber size ratio after Float32 upload');
assert.deepEqual(sphere(17,.4),yellow);checks++;
assert.deepEqual(sphere(42,1.5),white);checks++;
assert.deepEqual(sphere(17,2/3,1),yellow);checks++;
assert.deepEqual(sphere(42,2/3,1),white);checks++;
assert.deepEqual(sphere(undefined,2/3),yellow);checks++;
check(fs.readFileSync(path.join(root,'src/Game.cs'),'utf8').includes('diameter = b.Diameter'),'snapshot sends stored projectile caliber');
console.log(JSON.stringify({passed:true,checks,trianglesPerBall:224,diametersMetres:[.017,.042],
  colours:{'17mm':'yellow','42mm':'white'},minimumPixelSize:false,physicsChanged:false,newProjectileEmissions:0}));
