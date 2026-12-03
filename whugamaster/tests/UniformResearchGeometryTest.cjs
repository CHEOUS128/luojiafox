'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const {createHash}=require('node:crypto');
const uniform=require('./uniform-body-geometry.cjs'),original=require('../autoaim_bridge/tests/game-body-geometry.cjs');
const root=path.resolve(__dirname,'..'),out=path.resolve(process.argv[2]);fs.mkdirSync(out,{recursive:true});
let checks=0;const check=(value,message)=>{assert.ok(value,message);checks++;};
const roles=[1,3,4,7],rows=[];
for(const role of roles){
  const a=uniform.catalog()[role],b=original.catalog()[role];
  check(JSON.stringify(a.filter(p=>!['left','right'].includes(p.panel)))===JSON.stringify(b.filter(p=>!['left','right'].includes(p.panel))),'Only flank board changes');
  for(const low of [false,true]){
    const shape=uniform.geometry(role,low),old=original.geometry(role,low);
    for(let i=0;i<4;i++){
      check(Math.abs(shape[i].width-shape[0].width)<1e-12,'All public widths agree');
      check(Math.abs(shape[i].height-shape[0].height)<1e-12,'All public heights agree');
      check(shape[i].radius===old[i].radius&&shape[i].centerHeight===old[i].centerHeight,'Mount and radius preserved');
    }
    rows.push({role,low,shape});
  }
}
const generated=uniform.makeUniformSource(fs.readFileSync(path.join(root,'src/ArcadeBody.cs'),'utf8'));
const source=path.join(out,'ArcadeBody.uniform.cs'),test=path.join(out,'TraceCheck.cs'),exe=path.join(out,'trace-check.exe');fs.writeFileSync(source,generated);
fs.writeFileSync(test,`using System;using System.Collections.Generic;
class TraceCheck {static int Main(){int n=0;var catalog=(Dictionary<string,List<ArcadeBody.Part>>)ArcadeBody.Graphics();
 foreach(int role in new[]{1,3,4,7})foreach(bool low in new[]{false,true})foreach(var p in catalog[role.ToString()]){
 if(String.IsNullOrEmpty(p.panel))continue;bool side=p.panel=="left"||p.panel=="right";int axis=side?0:2;double sign=(p.panel=="front"||p.panel=="right")?1:-1;
 double fixedValue=p.vertices[p.faces[p.face][0]][axis], height=(low?.19:.93)*2/3,scale=2.0/3;
 double y=ArcadeBody.PartY(p,.485,height,scale),x=side?fixedValue:0,z=side?0:fixedValue;
 double nx=side?sign:0,nz=side?0:sign,hit;string panel;
 // Trace accepts horizontal body-normalized coordinates, physical vertical metres.
 if(!ArcadeBody.Trace(role,height,scale,0,z+nz*.20,y,x+nx*.20,z-nz*.01,y,x-nx*.01,out hit,out panel)||panel!=p.panel)throw new Exception("Center ray failed "+role+"/"+p.panel+"/"+low);
 n++;}
 Console.WriteLine(n);return 0;}}
`);
const compiler=path.join(process.env.WINDIR||'C:/Windows','Microsoft.NET/Framework64/v4.0.30319/csc.exe');
const built=spawnSync(compiler,['/nologo','/out:'+exe,source,test],{encoding:'utf8',windowsHide:true});assert.ifError(built.error);assert.equal(built.status,0,built.stdout+built.stderr);
const run=spawnSync(exe,[],{encoding:'utf8',windowsHide:true});assert.ifError(run.error);assert.equal(run.status,0,run.stdout+run.stderr);
const collisionChecks=Number(run.stdout.trim());assert.equal(collisionChecks,32);
const result={passed:true,geometryChecks:checks,collisionCenterRays:collisionChecks,newProjectileEmissions:0,
  sourceSha256:createHash('sha256').update(generated).digest('hex'),rows,
  meaning:'Four public receiver sizes in an explicitly changed research world; production geometry untouched. Rays are geometry checks, not shots or hit-rate evidence.'};
fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify({passed:true,geometryChecks:checks,collisionCenterRays:collisionChecks,newProjectileEmissions:0}));
