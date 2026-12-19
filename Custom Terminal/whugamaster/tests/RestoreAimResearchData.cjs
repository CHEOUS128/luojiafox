'use strict';
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const root=path.resolve(process.argv[2]||'开发记录/自瞄研究_20261202'),manifest=JSON.parse(fs.readFileSync(path.join(root,'compressed-data-index.json')));
const digest=data=>createHash('sha256').update(data).digest('hex');let restored=0,verified=0;
for(const entry of manifest.files) {
  const destination=path.resolve(root,entry.file),archive=path.resolve(root,entry.archive);
  for(const file of [destination,archive])assert.ok(file.startsWith(root+path.sep),'archive target stays inside research directory');
  const packed=fs.readFileSync(archive);assert.equal(digest(packed),entry.archiveSha256);
  const data=zlib.gunzipSync(packed);assert.equal(digest(data),entry.sha256);
  if(fs.existsSync(destination))assert.equal(digest(fs.readFileSync(destination)),entry.sha256,'existing local evidence must match');
  else {fs.mkdirSync(path.dirname(destination),{recursive:true});fs.writeFileSync(destination,data);restored++;}verified++;
}
console.log(JSON.stringify({verified,restored}));
