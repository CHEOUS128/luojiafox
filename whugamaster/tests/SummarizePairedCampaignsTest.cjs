'use strict';
const assert=require('node:assert/strict'),{mean,resample,intervals}=require('./SummarizePairedCampaigns.cjs');
assert.equal(mean([-.1,0,.1]),0);assert.deepEqual(resample([[.1]],100,7),[]);
const a=intervals([[.1,.1]],20000,7,10);assert.deepEqual(a.unadjusted95,[.1,.1]);assert.deepEqual(a.allClaimsFamily95,[.1,.1]);assert.equal(a.inferenceStatus,'exploratory-low-cluster-count');assert.equal(a.identicalDifferencesInStrata[0],true);
const b=intervals([[-.1,.1]],20000,7,10);assert.deepEqual(b.unadjusted95,[-.1,.1]);assert.deepEqual(b.allClaimsFamily95,[-.1,.1]);assert.equal(b.minimumIndependentSeedPairs,2);
const c=intervals([[.2,.2],[-.1,-.1]],20000,9,20);assert.deepEqual(c.unadjusted95,[.05,.05]);assert.deepEqual(c.allClaimsFamily95,[.05,.05]);
assert.deepEqual(resample([[-.1,.1]],100,42),resample([[-.1,.1]],100,42));assert.deepEqual(intervals([[.1]],20000,7,10).unadjusted95,[null,null]);
const d=intervals([[-.1,-.05,0,.05,.1,.2]],20000,101,100);assert.ok(d.allClaimsFamily95[0]<=d.unadjusted95[0]);assert.ok(d.allClaimsFamily95[1]>=d.unadjusted95[1]);
console.log(JSON.stringify({assertions:15,newProjectileEmissions:0,status:'passed'}));
