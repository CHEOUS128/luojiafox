'use strict';
// Retain local original files. Compressed copies are the portable archive.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const root=path.resolve(process.argv[2]||'开发记录/自瞄研究_20261202');
const digest=data=>createHash('sha256').update(data).digest('hex');
function walk(directory){return fs.readdirSync(directory,{withFileTypes:true}).flatMap(item=>{
  const file=path.join(directory,item.name);return item.isDirectory()?walk(file):[file];});}
const index=[];
for(const file of walk(root).filter(x=>x.endsWith('.jsonl'))) {
  const data=fs.readFileSync(file),packed=zlib.gzipSync(data,{level:9}),archive=file+'.gz';
  assert.deepEqual(zlib.gunzipSync(packed),data);fs.writeFileSync(archive,packed);
  index.push({file:path.relative(root,file).replaceAll('\\','/'),archive:path.relative(root,archive).replaceAll('\\','/'),
    bytes:data.length,sha256:digest(data),archiveBytes:packed.length,archiveSha256:digest(packed),
    lines:data.toString('utf8').split('\n').filter(Boolean).length});
}
const report={schema:'whuga-research-data-archive-v1',root,files:index,
  note:'Files include inputs, frame outputs, scorer truth and existing supplemental records. Line counts are not new emitted shots; use completed trial reports for emissions.'};
fs.writeFileSync(path.join(root,'compressed-data-index.json'),JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify({files:index.length,originalBytes:index.reduce((s,x)=>s+x.bytes,0),compressedBytes:index.reduce((s,x)=>s+x.archiveBytes,0)}));
