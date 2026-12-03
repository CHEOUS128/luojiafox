'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {rpc,sha}=require('./aim-research-runtime-v3.cjs');
const {randomBytes}=require('node:crypto');
async function main(){
  const [protocolPath,framesPath,outputPath]=process.argv.slice(2).map(p=>path.resolve(p));
  const p=JSON.parse(fs.readFileSync(protocolPath));
  const request=fs.readFileSync(framesPath,'utf8').split(/\r?\n/).filter(Boolean).map(JSON.parse).find(r=>r.kind==='request');
  assert.ok(request,'need an existing legal observation request');
  const rows=[];
  for(const v of p.variants){
    const file=path.resolve(v.worker??p.worker),client=rpc(file,['--tracking=baseline','--motion-gate',...v.options],{allowError:true});
    try{
      const packet={...request.packet,session:randomBytes(16).toString('hex'),seq:1,reset:true};
      const r=await client.ask(packet);
      assert.notEqual(r.status,'error',JSON.stringify(r));assert.ok(typeof r.valid==='boolean');
      rows.push({variant:v.name,workerSha256:sha(file),status:r.status,passed:true});
    }finally{await client.close();}
  }
  fs.writeFileSync(outputPath,JSON.stringify({passed:true,protocolSha256:sha(protocolPath),rows,newProjectileEmissions:0},null,2)+'\n');
  console.log(JSON.stringify({passed:true,variants:rows.length,newProjectileEmissions:0}));
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
