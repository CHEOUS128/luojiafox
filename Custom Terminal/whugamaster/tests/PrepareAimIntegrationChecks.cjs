'use strict';
const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'),out=path.join(root,'开发记录/自瞄总评_20261202');
const p=JSON.parse(fs.readFileSync(path.join(out,'protocols/radius-independent-clean-screen.json')));
function save(name,seed,scenes,runs,shots,common,split){const data={...p,name,seed,scenes,runs,shots,common:{...p.common,...common},split};const file=path.join(out,'protocols',name+'.json');if(fs.existsSync(file))throw Error('Frozen '+name);fs.writeFileSync(file,JSON.stringify(data,null,2)+'\n');}
const roles=[];for(const role of [1,4,7])for(const motion of ['stationary','fullspeed-reversal','spin'])roles.push({name:`role${role}-${motion}-5m`,options:{role,motion,'shooter-motion':'stationary',distance:5}});
save('radius-role-geometry-check',910001,roles,2,50,{'geometry-mode':'ideal'},'role-geometry-check');
save('radius-public-size-mismatch-check',930001,[p.scenes[0],p.scenes[1],p.scenes[2],p.scenes[6],p.scenes[8],p.scenes[9]],2,50,{'geometry-mode':'public-front'},'size-mismatch-check');
save('radius-realtime-clock-check',950001,[p.scenes[0],p.scenes[2]],1,20,{clock:'realtime','extra-compute-ms':0,'geometry-mode':'ideal'},'realtime-integration-clock-check');
console.log(JSON.stringify({plannedShots:3080,notFinalConfirmation:true}));
