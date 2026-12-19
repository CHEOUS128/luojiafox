'use strict';
// Compile the game's owning Catalog, so offline observation fixtures cannot
// silently keep old panel sizes when rendering/collision geometry changes.
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process');
let cache;
function catalog(){
  if(cache)return cache;
  const root=path.resolve(__dirname,'../..'),tmp=fs.mkdtempSync(path.join(os.tmpdir(),'whuga-geometry-'));
  try{
    const csc=path.join(process.env.WINDIR||'C:/Windows','Microsoft.NET/Framework64/v4.0.30319/csc.exe');
    const exe=path.join(tmp,'catalog.exe');
    const build=spawnSync(csc,['/nologo','/codepage:65001','/r:System.Web.Extensions.dll','/out:'+exe,
      path.join(root,'src/ArcadeBody.cs'),path.join(root,'tests/ExportBodyCatalog.cs')],{encoding:'utf8',windowsHide:true});
    if(build.error||build.status!==0)throw Error('Catalog export compile failed: '+(build.error||build.stdout+build.stderr));
    const run=spawnSync(exe,[],{encoding:'utf8',windowsHide:true});
    if(run.error||run.status!==0)throw Error('Catalog export failed: '+(run.error||run.stderr));
    cache=JSON.parse(run.stdout);return cache;
  }finally{
    if(path.dirname(path.resolve(tmp))!==path.resolve(os.tmpdir())||!path.basename(tmp).startsWith('whuga-geometry-'))throw Error('Unexpected geometry temp path');
    fs.rmSync(tmp,{recursive:true,force:true});
  }
}
function geometry(role=3,low=false,scale=2/3){
  const height=(low?.19:.93)*scale;
  return ['front','right','back','left'].map(name=>{
    const part=catalog()[String(role)].find(p=>p.panel===name),side=name==='left'||name==='right';
    const along=side?2:0,fixed=side?0:2,poly=part.faces[part.face].map(i=>part.vertices[i]);
    const min=k=>Math.min(...poly.map(p=>p[k])),max=k=>Math.max(...poly.map(p=>p[k]));
    const reference=part.rigidReferenceHeight*scale;
    const centerHeight=Math.max(part.rigidMountY*height,part.rigidHalfHeight*reference+part.rigidGroundClearance*scale);
    return {name,width:.77*(max(along)-min(along))*scale,height:.76*(max(1)-min(1))*reference,
      radius:(Math.abs(poly[0][fixed])+.0009)*scale,centerHeight};
  });
}
module.exports={geometry,catalog};
