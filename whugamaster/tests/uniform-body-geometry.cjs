'use strict';
// Research-world geometry only. The generated C# catalog is shared by the
// fixture's collision and this sensor's catalog export. Production is untouched.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const base=require('../autoaim_bridge/tests/game-body-geometry.cjs');
const root=path.resolve(__dirname,'..');let uniformCatalog;
function makeUniformSource(source){
  const old='Rounded(boardHalfHeight,length*(role==1?.54:.5),.044)',replacement='Rounded(boardHalfHeight,width*(role==1?.65:.5),.045)';
  assert.equal(source.split(old).length-1,1,'Exact source guard: one flank-board definition');
  return source.replace(old,replacement);
}
function catalog(){
  if(uniformCatalog)return uniformCatalog;
  const tmp=fs.mkdtempSync(path.join(os.tmpdir(),'whuga-uniform-'));
  try{
    const source=path.join(tmp,'ArcadeBody.uniform.cs'),exe=path.join(tmp,'uniform-catalog.exe');
    fs.writeFileSync(source,makeUniformSource(fs.readFileSync(path.join(root,'src/ArcadeBody.cs'),'utf8')));
    const compiler=path.join(process.env.WINDIR||'C:/Windows','Microsoft.NET/Framework64/v4.0.30319/csc.exe');
    const built=spawnSync(compiler,['/nologo','/codepage:65001','/r:System.Web.Extensions.dll','/out:'+exe,source,path.join(root,'tests/ExportBodyCatalog.cs')],{encoding:'utf8',windowsHide:true});
    assert.ifError(built.error);assert.equal(built.status,0,built.stdout+built.stderr);
    const run=spawnSync(exe,[],{encoding:'utf8',windowsHide:true});assert.ifError(run.error);assert.equal(run.status,0,run.stderr);
    uniformCatalog=JSON.parse(run.stdout);return uniformCatalog;
  }finally{
    assert.equal(path.dirname(path.resolve(tmp)),path.resolve(os.tmpdir()));assert.ok(path.basename(tmp).startsWith('whuga-uniform-'));
    fs.rmSync(tmp,{recursive:true,force:true});
  }
}
function geometry(role=3,low=false,scale=2/3){
  const height=(low?.19:.93)*scale;
  return ['front','right','back','left'].map(name=>{
    const part=catalog()[String(role)].find(p=>p.panel===name),side=name==='left'||name==='right',along=side?2:0,fixed=side?0:2;
    const poly=part.faces[part.face].map(i=>part.vertices[i]),min=k=>Math.min(...poly.map(p=>p[k])),max=k=>Math.max(...poly.map(p=>p[k]));
    const reference=part.rigidReferenceHeight*scale,centerHeight=Math.max(part.rigidMountY*height,part.rigidHalfHeight*reference+part.rigidGroundClearance*scale);
    return {name,width:.77*(max(along)-min(along))*scale,height:.76*(max(1)-min(1))*reference,radius:(Math.abs(poly[0][fixed])+.0009)*scale,centerHeight};
  });
}
function geometryForMode(role,mode){return mode==='public-uniform'?geometry(role):base.geometry(role);}
module.exports={makeUniformSource,catalog,geometry,geometryForMode};
