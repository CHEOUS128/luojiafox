'use strict';
const fs=require('node:fs'),path=require('node:path');
const {replaceOnce,snapshot}=require('../planner/prepare.cjs');
const own=__dirname,original=path.resolve(own,'../..'),repo=path.resolve(original,'../..');
function apply(source){
  fs.copyFileSync(path.join(own,'dynamics_model.hpp'),path.join(source,'dynamics_model.hpp'));
  fs.copyFileSync(path.join(own,'candidate.cmake'),path.join(source,'dynamics_candidate.cmake'));
  const hook=path.join(source,'game_innovation.cmake');let cmake=fs.readFileSync(hook,'utf8');
  cmake=replaceOnce(cmake,'file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_target.cpp"','include("${CMAKE_CURRENT_SOURCE_DIR}/dynamics_candidate.cmake")\nfile(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_target.cpp"');fs.writeFileSync(hook,cmake);
  let worker=fs.readFileSync(path.join(source,'worker.cpp'),'utf8').replaceAll('\r\n','\n');
  worker=replaceOnce(worker,'#include "game_planner.hpp"','#include "game_planner.hpp"\n#include "dynamics_model.hpp"');
  worker=replaceOnce(worker,'const char* worker_build() {',`const char* worker_build() {
  if(whuga::dynamics::enabled())return whuga::dynamics::mode==whuga::dynamics::Mode::ca?
    "whuga-game-dynamics-ca-20261202-v2":"whuga-game-dynamics-singer-20261202-v2";`);
  worker=replaceOnce(worker,'        auto planning_target = target;','        auto planning_target = target;\n        if(whuga::dynamics::enabled())planning_target.dynamics_forecast_only();');
  worker=replaceOnce(worker,'      result["velocity"] = {state[1], state[3], state[5]};',`      result["velocity"] = {state[1], state[3], state[5]};
      result["dynamicsDiagnostics"]={{"model",whuga::dynamics::name()},{"dimensions",state.size()},
        {"tauSeconds",whuga::dynamics::tau},{"jerkSpectralDensity",whuga::dynamics::jerkSpectralDensity},
        {"accelerationVariance",whuga::dynamics::accelerationVariance},
        {"apparentAcceleration",state.size()==14?Json({state[11],state[12],state[13]}):Json(nullptr)}};`);
  worker=replaceOnce(worker,'      if(option=="--tracking=baseline")',`      if(option=="--dynamics=cv")whuga::dynamics::mode=whuga::dynamics::Mode::cv;
      else if(option=="--dynamics=ca")whuga::dynamics::mode=whuga::dynamics::Mode::ca;
      else if(option=="--dynamics=singer")whuga::dynamics::mode=whuga::dynamics::Mode::singer;
      else if(option=="--tracking=baseline")`);
  fs.writeFileSync(path.join(source,'worker.cpp'),worker);
  let quality=fs.readFileSync(path.join(source,'game_quality.hpp'),'utf8').replaceAll('\r\n','\n');
  quality='#include "dynamics_model.hpp"\n'+quality;
  quality=replaceOnce(quality,'  const Eigen::Matrix3d covariance = j * p * j.transpose();',`  Eigen::Matrix3d covariance;
  if(p.cols()==11)covariance=j*p*j.transpose();
  else { Eigen::MatrixXd full=Eigen::MatrixXd::Zero(3,p.cols());full.leftCols(11)=j;covariance=full*p*full.transpose(); }`);
  fs.writeFileSync(path.join(source,'game_quality.hpp'),quality);
}
if(require.main===module){
  const dest=path.resolve(process.argv[2]||path.join(process.env.LOCALAPPDATA,'luojiafox/whugamaster/aim-total-20261202/dynamics-v2'));
  if(fs.existsSync(dest))throw Error('Keep previous evidence: destination exists');
  const source=path.join(dest,'source');fs.mkdirSync(source,{recursive:true});
  for(const ent of fs.readdirSync(original,{withFileTypes:true}))if(ent.isFile()&&/\.(cpp|hpp|inc|cmake|json|txt)$/.test(ent.name))fs.copyFileSync(path.join(original,ent.name),path.join(source,ent.name));
  for(const sub of ['vendor','shims','tests','_deps'])fs.cpSync(path.join(original,sub),path.join(source,sub),{recursive:true});
  let cmake=fs.readFileSync(path.join(source,'CMakeLists.txt'),'utf8');
  cmake=replaceOnce(cmake,'get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)',`set(REPOSITORY_ROOT "${repo.replaceAll('\\','/')}")`);
  cmake+='\nadd_executable(whuga-dynamics-model-test EXCLUDE_FROM_ALL dynamics-model-test.cpp)\ntarget_include_directories(whuga-dynamics-model-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/_deps/eigen-3.4.0")\n';
  fs.writeFileSync(path.join(source,'CMakeLists.txt'),cmake);apply(source);
  fs.copyFileSync(path.join(own,'model-test.cpp'),path.join(source,'dynamics-model-test.cpp'));
  fs.writeFileSync(path.join(dest,'source-manifest.json'),JSON.stringify({schema:'dynamics-source-freeze-v1',source,files:snapshot(source),createdAt:new Date().toISOString()},null,2));
  const build=`@echo off\r\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\Common7\\Tools\\VsDevCmd.bat" -no_logo -arch=amd64\r\nif errorlevel 1 exit /b 1\r\nset VSLANG=1033\r\ncmake -S "${source}" -B "${path.join(dest,'build')}" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DGAME_RUNTIME_DIR=${path.join(dest,'bin')}"\r\nif errorlevel 1 exit /b 1\r\ncmake --build "${path.join(dest,'build')}" --target whuga-autoaim-game whuga-dynamics-model-test -j 2\r\nexit /b %errorlevel%\r\n`;
  fs.writeFileSync(path.join(dest,'build.cmd'),build);console.log(JSON.stringify({source,dest,build:path.join(dest,'build.cmd')}));
}
module.exports={apply};
