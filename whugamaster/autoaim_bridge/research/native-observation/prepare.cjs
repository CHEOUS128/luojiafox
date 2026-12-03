'use strict';
// Restore only the vendor YPD measurement equation/noise/Jacobian in an
// isolated game-protocol clone. This is not a Linux/CUDA entry-point build.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const original=path.resolve(__dirname,'../..'),repo=path.resolve(original,'../..');
const hash=file=>crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
function once(text,a,b){if(text.split(a).length!==2)throw Error('Native observation source drift: '+a.slice(0,80));return text.replace(a,b);}
function apply(source){
 const trackingFile=path.join(source,'game_tracking.cmake');let tracking=fs.readFileSync(trackingFile,'utf8').replaceAll('\r\n','\n');
 const first='guarded_replace(GAME_TARGET [=[  auto center_yaw = std::atan2(armor.xyz_in_world[1], armor.xyz_in_world[0]);';
 const next='guarded_replace(GAME_TARGET [=[    Eigen::Vector3d ypd = tools::xyz2ypd(xyza.head(3));';
 const start=tracking.indexOf(first),end=tracking.indexOf(next);if(start<0||end<=start)throw Error('Native measurement adapter boundaries missing');
 const removed=tracking.slice(start,end);if((removed.match(/guarded_replace\(GAME_TARGET/g)||[]).length!==5)throw Error('Expected exactly five Cartesian measurement replacements');
 tracking=tracking.slice(0,start)+'# Native-observation research: retain original vendor YPD R/h/residual/z/Jacobian.\n'+tracking.slice(end);
 tracking=tracking.replace('# Keep the existing explicit game observation adapter: Cartesian plate position\n# and normal yaw. The original 11-D vehicle state/dynamics remain; its velocity\n# here is apparent relative motion, never an independently known world velocity.\n# The ideal corner adapter keeps continuous points: allow 5 mm position error\n# and one degree of normal-yaw error, instead of camera-era angular/range noise.',
 '# This isolated clone restores vendor YPD measurement math. Coordinate origin,\n# capture timestamps, game association and confirmation timing remain explicit adapters.');
 fs.writeFileSync(trackingFile,tracking);fs.writeFileSync(path.join(source,'native-observation-removed-adapter.txt'),removed);
 let worker=fs.readFileSync(path.join(source,'worker.cpp'),'utf8').replaceAll('\r\n','\n');
 worker=once(worker,'const char* worker_build() {','const char* worker_build() {\n  return "whuga-native-ypd-observation-research-20261202-v1";');
 fs.writeFileSync(path.join(source,'worker.cpp'),worker);
 return {measurement:'vendor YPD + armor normal yaw',retained:'game input/time/association/confirmation/Planner adapters',removedCartesianReplacements:5,
   unsupportedCombination:'Cartesian pixel-R/measurement adapters must not be combined without transforming covariance to YPD'};
}
function snapshot(folder){const files=[];function walk(p){for(const ent of fs.readdirSync(p,{withFileTypes:true})){const file=path.join(p,ent.name);if(ent.isDirectory())walk(file);else files.push({path:path.relative(folder,file).replaceAll('\\','/'),bytes:fs.statSync(file).size,sha256:hash(file)});}}walk(folder);return files;}
if(require.main===module){
 const dest=path.resolve(process.argv[2]);if(fs.existsSync(dest))throw Error('Fresh destination required');const source=path.join(dest,'source');fs.mkdirSync(source,{recursive:true});
 for(const ent of fs.readdirSync(original,{withFileTypes:true}))if(ent.isFile()&&/\.(cpp|hpp|inc|cmake|json|txt)$/.test(ent.name))fs.copyFileSync(path.join(original,ent.name),path.join(source,ent.name));
 for(const sub of ['vendor','shims','tests','_deps'])fs.cpSync(path.join(original,sub),path.join(source,sub),{recursive:true});
 let cmake=fs.readFileSync(path.join(source,'CMakeLists.txt'),'utf8');cmake=once(cmake,'get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)',`set(REPOSITORY_ROOT "${repo.replaceAll('\\','/')}")`);fs.writeFileSync(path.join(source,'CMakeLists.txt'),cmake);
 const description=apply(source);fs.writeFileSync(path.join(dest,'source-manifest.json'),JSON.stringify({schema:'native-observation-source-freeze-v1',source,description,createdAt:new Date().toISOString(),files:snapshot(source)},null,2)+'\n');
 const build=`@echo off\r\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\Common7\\Tools\\VsDevCmd.bat" -no_logo -arch=amd64\r\nif errorlevel 1 exit /b 1\r\nset VSLANG=1033\r\ncmake -S "${source}" -B "${path.join(dest,'build')}" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DGAME_RUNTIME_DIR=${path.join(dest,'bin')}"\r\nif errorlevel 1 exit /b 1\r\ncmake --build "${path.join(dest,'build')}" --target whuga-autoaim-game -j 2\r\nexit /b %errorlevel%\r\n`;
 fs.writeFileSync(path.join(dest,'build.cmd'),build);console.log(JSON.stringify({dest,source,description}));
}
module.exports={apply,snapshot};
