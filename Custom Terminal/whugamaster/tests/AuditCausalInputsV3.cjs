'use strict';
// Offline provenance/contract audit: no controller execution and no new shots.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const {canonicalObservation}=require('./aim-research-contract.cjs');
const folder=path.resolve(process.argv[2]),rows=JSON.parse(fs.readFileSync(path.join(folder,'runs.json')));let requests=0;
const results=[];
for(const row of rows){
  const file=path.join(folder,row.report),report=JSON.parse(fs.readFileSync(file)),hash=createHash('sha256');
  const frames=fs.readFileSync(path.join(path.dirname(file),'frames.jsonl'),'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);let count=0;
  for(const frame of frames.filter(f=>f.kind==='request')){
    const canonical=canonicalObservation(frame.packet);assert.deepEqual(frame.packet,canonical,'Canonical legal request');
    hash.update(JSON.stringify(frame.packet)+'\n');count++;
  }
  assert.equal(count,report.workerFrames);assert.equal(hash.digest('hex'),report.inputSha256,'Actually logged request bytes agree with online input digest');
  requests+=count;results.push({report:row.report,requests:count,passed:true});
}
const result={schema:'whuga-causal-input-audit-v1',passed:true,runs:results.length,requests,newProjectileEmissions:0,results,
  meaning:'Offline checks of all recorded worker requests; no engine positions, velocities, IDs, scene labels or future values. Does not prove an RGB detector is present.'};
fs.writeFileSync(path.join(folder,'input-audit.json'),JSON.stringify(result,null,2)+'\n');console.log(JSON.stringify({passed:true,runs:results.length,requests,newProjectileEmissions:0}));
