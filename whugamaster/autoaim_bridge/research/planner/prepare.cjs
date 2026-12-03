'use strict';
// Copy and freeze inputs before building. This script never edits production.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const own=__dirname,original=path.resolve(own,'../..'),repo=path.resolve(original,'../..');
const sha=file=>crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
function replaceOnce(text,a,b){if(text.split(a).length!==2)throw Error('Source drift: '+a.slice(0,90));return text.replace(a,b);}
function apply(source){
  fs.copyFileSync(path.join(own,'planner_candidate.hpp'),path.join(source,'planner_candidate.hpp'));
  fs.copyFileSync(path.join(own,'candidate.cmake'),path.join(source,'planner_candidate.cmake'));
  let cmake=fs.readFileSync(path.join(source,'CMakeLists.txt'),'utf8');
  cmake=replaceOnce(cmake,'file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.hpp"',
    'include("${CMAKE_CURRENT_SOURCE_DIR}/planner_candidate.cmake")\nfile(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.hpp"');
  fs.writeFileSync(path.join(source,'CMakeLists.txt'),cmake);
  let worker=fs.readFileSync(path.join(source,'worker.cpp'),'utf8').replaceAll('\r\n','\n');
  worker=replaceOnce(worker,'#include "game_planner.hpp"','#include "game_planner.hpp"\n#include "planner_candidate.hpp"');
  worker=replaceOnce(worker,'const char* worker_build() {',`const char* worker_build() {
  if(whuga::planner_candidate::direct||whuga::planner_candidate::sequence||whuga::planner_candidate::hysteresis)
    return "whuga-game-planner-research-20261202-v2";`);
  worker=replaceOnce(worker,'        auto_aim::Plan plan{};',
    '        whuga::planner_candidate::begin(frame.reset,tracker_->state()=="tracking");\n        auto_aim::Plan plan{};');
  worker=replaceOnce(worker,'        result["planningTime"] = frame.time + frame.prediction->delay;',
    `        result["planningTime"] = frame.time + frame.prediction->delay;
        result["plannerCandidate"]={{"direct",whuga::planner_candidate::direct},{"hysteresis",whuga::planner_candidate::hysteresis},
          {"sequence",whuga::planner_candidate::sequence},{"estimatedCenterBoard",whuga::planner_candidate::centerBoard},
          {"retainedSamples",whuga::planner_candidate::retained},{"switches",whuga::planner_candidate::switches},
          {"referenceBoards",whuga::planner_candidate::referenceBoards}};
        if(plan.control&&whuga::planner_candidate::sequence)result["planSequence"]={
          {"schema","whuga-estimated-plan-sequence-v1"},{"referenceTime",frame.time+frame.prediction->delay},
          {"dt",.01},{"validUntilSeconds",.4},{"samples",whuga::planner_candidate::samples}};`);
  worker=replaceOnce(worker,'          calibration_.apply(result["quality"]);',`          calibration_.apply(result["quality"]);
          if(whuga::planner_candidate::hysteresis) {
            result["quality"]["valid"]=false;
            result["quality"]["probability"]=nullptr;
            result["quality"]["reason"]="research_plate_policy_quality_not_evaluated";
            result["quality"]["level"]="unknown";
            result["quality"]["calibrated"]=false;
          }`);
  worker=replaceOnce(worker,'      if(option=="--tracking=baseline")',
    `      if(option=="--planner-output=mpc")whuga::planner_candidate::direct=false;
      else if(option=="--planner-output=direct")whuga::planner_candidate::direct=true;
      else if(option=="--planner-sequence=off")whuga::planner_candidate::sequence=false;
      else if(option=="--planner-sequence=on")whuga::planner_candidate::sequence=true;
      else if(option=="--planner-plate=nearest")whuga::planner_candidate::hysteresis=false;
      else if(option=="--planner-plate=hysteresis")whuga::planner_candidate::hysteresis=true;
      else if(option=="--tracking=baseline")`);
  fs.writeFileSync(path.join(source,'worker.cpp'),worker);
}
function snapshot(folder){const list=[];function walk(p){for(const ent of fs.readdirSync(p,{withFileTypes:true})){const f=path.join(p,ent.name);if(ent.isDirectory())walk(f);else list.push({path:path.relative(folder,f).replaceAll('\\','/'),bytes:fs.statSync(f).size,sha256:sha(f)});}}walk(folder);return list;}
if(require.main===module){
  const dest=path.resolve(process.argv[2]||path.join(process.env.LOCALAPPDATA,'luojiafox/whugamaster/aim-total-20261202/planner-v1'));
  if(fs.existsSync(dest))throw Error('Keep previous evidence: destination exists');
  const source=path.join(dest,'source');fs.mkdirSync(source,{recursive:true});
  for(const ent of fs.readdirSync(original,{withFileTypes:true}))if(ent.isFile()&&/\.(cpp|hpp|inc|cmake|json|txt)$/.test(ent.name))fs.copyFileSync(path.join(original,ent.name),path.join(source,ent.name));
  for(const sub of ['vendor','shims','tests','_deps'])fs.cpSync(path.join(original,sub),path.join(source,sub),{recursive:true});
  let cmake=fs.readFileSync(path.join(source,'CMakeLists.txt'),'utf8');
  cmake=replaceOnce(cmake,'get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)',`set(REPOSITORY_ROOT "${repo.replaceAll('\\','/')}")`);
  fs.writeFileSync(path.join(source,'CMakeLists.txt'),cmake);apply(source);
  fs.copyFileSync(path.resolve(original,'../web/aim-control.js'),path.join(dest,'controller-baseline.cjs'));
  fs.writeFileSync(path.join(dest,'source-manifest.json'),JSON.stringify({schema:'planner-source-freeze-v1',source,files:snapshot(source),controllerSha256:sha(path.join(dest,'controller-baseline.cjs')),createdAt:new Date().toISOString()},null,2));
  const build=`@echo off\r\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\Common7\\Tools\\VsDevCmd.bat" -no_logo -arch=amd64\r\nif errorlevel 1 exit /b 1\r\nset VSLANG=1033\r\ncmake -S "${source}" -B "${path.join(dest,'build')}" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DGAME_RUNTIME_DIR=${path.join(dest,'bin')}"\r\nif errorlevel 1 exit /b 1\r\ncmake --build "${path.join(dest,'build')}" --target whuga-autoaim-game -j 2\r\nexit /b %errorlevel%\r\n`;
  fs.writeFileSync(path.join(dest,'build.cmd'),build);console.log(JSON.stringify({source,dest,build:path.join(dest,'build.cmd')}));
}
module.exports={apply,replaceOnce,snapshot};
