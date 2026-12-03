'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const {rpc}=require('./aim-research-runtime-v3.cjs'),{canonicalObservation}=require('./aim-research-contract.cjs');
const destination=path.resolve(process.argv[2]),framesFile=path.resolve(process.argv[3]),out=path.resolve(process.argv[4]);fs.mkdirSync(out,{recursive:true});
const source=path.join(destination,'source'),exe=path.join(destination,'bin/whuga-autoaim-game.exe'),sha=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const generated=fs.readFileSync(path.join(destination,'build/generated/game_target.cpp'),'utf8').replaceAll('\r\n','\n');
const vendor=fs.readFileSync(path.join(source,'vendor/luojiafox_autoaim/tasks/auto_aim/target.cpp'),'utf8').replaceAll('\r\n','\n');
let checks=0;const yes=(x,message)=>{assert.ok(x,message);checks++;};
for(const snippet of [
 'Eigen::VectorXd R_dig{\n    {ekf_r_pos, ekf_r_pos, log(std::abs(delta_angle) + 1) + 1,\n     log(std::abs(armor.ypd_in_world[2]) + 1) / 200 + 9e-2}};',
 'Eigen::VectorXd ypd = tools::xyz2ypd(xyz);',
 'return {ypd[0], ypd[1], ypd[2], angle};',
 'c[0] = tools::limit_rad(c[0]);\n    c[1] = tools::limit_rad(c[1]);\n    c[3] = tools::limit_rad(c[3]);',
 'const Eigen::VectorXd & ypd = armor.ypd_in_world;',
 'Eigen::VectorXd z{{ypd[0], ypd[1], ypd[2], ypr[0]}};',
 'Eigen::MatrixXd H_armor_ypd = tools::xyz2ypd_jacobian(armor_xyz);',
 'return H_armor_ypda * H_armor_xyza;'])yes(generated.includes(snippet)&&vendor.includes(snippet),'Original measurement expression restored: '+snippet.slice(0,50));
yes(!generated.includes('constexpr double game_position_variance'),'Cartesian R not active');
yes(!generated.includes('return {xyz[0], xyz[1], xyz[2], angle};'),'Cartesian h not active');
const manifest=JSON.parse(fs.readFileSync(path.join(destination,'source-manifest.json')));
for(const f of manifest.files)yes(sha(path.join(source,f.path))===f.sha256,'Frozen source unchanged '+f.path);
async function main(){
 const peer=rpc(exe,['--tracking=baseline','--motion-gate'],{allowError:true}),outputs=[],statuses={};
 const packets=fs.readFileSync(framesFile,'utf8').trim().split(/\r?\n/).map(JSON.parse).filter(x=>x.kind==='request').map(x=>canonicalObservation(x.packet));
 try{for(const p of packets){const r=await peer.ask(p);yes(r.status!=='error'&&!r.error,'Native YPD handles legal same-frame packet');statuses[r.status]=(statuses[r.status]??0)+1;
  if(r.valid){yes(Number.isFinite(r.yaw)&&Number.isFinite(r.pitch),'Finite native control reference');yes(Math.abs(r.planningTime-(p.time+p.prediction.delaySeconds))<1e-10,'Same capture/plan time');}
  outputs.push({seq:p.seq,status:r.status,valid:r.valid,build:r.build,planningTime:r.planningTime,yaw:r.yaw,pitch:r.pitch});
 }}finally{await peer.close();}
 yes((statuses.tracking??0)>0,'Actual native worker reaches tracking');
 const result={passed:true,checks,packets:packets.length,statuses,exe,exeSha256:sha(exe),generatedTargetSha256:sha(path.join(destination,'build/generated/game_target.cpp')),sourceManifestSha256:sha(path.join(destination,'source-manifest.json')),
  observation:'Original vendor YPD R/h/z/residual/Jacobian restored; game coordinate, timing, solver geometry and association remain adapters',newProjectileEmissions:0,
  limitation:'Mathematical-path cross-check only; not original CUDA/Linux/full detector or official competition entry acceptance'};
 fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(result,null,2)+'\n');fs.writeFileSync(path.join(out,'replay.json'),JSON.stringify(outputs,null,2)+'\n');console.log(JSON.stringify(result));
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
