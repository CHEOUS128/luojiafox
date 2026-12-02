'use strict';
// Preserve existing compressed evidence byte-for-byte, including gzip-only
// module traces. New raw records receive a portable, verified gzip archive.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const root=path.resolve(process.argv[2]||'开发记录/自瞄研究续作_20261202');
const sha=b=>createHash('sha256').update(b).digest('hex');
function walk(d){return fs.readdirSync(d,{withFileTypes:true}).flatMap(e=>e.isDirectory()?walk(path.join(d,e.name)):[path.join(d,e.name)]);}
const files=walk(root),raw=new Set(files.filter(f=>f.endsWith('.jsonl'))),archives=new Set(files.filter(f=>f.endsWith('.jsonl.gz'))),index=[];
for(const file of [...raw,...[...archives].filter(f=>!raw.has(f.slice(0,-3))).map(f=>f.slice(0,-3))].sort()){
  const archive=file+'.gz',rawExists=fs.existsSync(file),archiveExists=fs.existsSync(archive);
  const data=rawExists?fs.readFileSync(file):zlib.gunzipSync(fs.readFileSync(archive));
  const packed=archiveExists?fs.readFileSync(archive):zlib.gzipSync(data,{level:6});
  assert.deepEqual(zlib.gunzipSync(packed),data,'Preserve existing archive only when it matches actual raw evidence');
  if(!archiveExists)fs.writeFileSync(archive,packed);
  index.push({file:path.relative(root,file).replaceAll('\\','/'),archive:path.relative(root,archive).replaceAll('\\','/'),
    bytes:data.length,sha256:sha(data),archiveBytes:packed.length,archiveSha256:sha(packed),
    lines:data.toString('utf8').split('\n').filter(Boolean).length,rawPresentAtArchive:rawExists,existingArchivePreserved:archiveExists});
}
const report={schema:'whuga-research-data-archive-v1',root,files:index,
  note:'Raw originals remain local. Existing gzip-only evidence is indexed as well. Replays, checks and log lines are not extra projectile emissions.'};
fs.writeFileSync(path.join(root,'compressed-data-index.json'),JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify({files:index.length,originalBytes:index.reduce((n,r)=>n+r.bytes,0),compressedBytes:index.reduce((n,r)=>n+r.archiveBytes,0),gzipOnly:index.filter(r=>!r.rawPresentAtArchive).length}));
