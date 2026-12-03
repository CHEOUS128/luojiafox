'use strict';
const fs=require('node:fs'),path=require('node:path'),{spawnSync}=require('node:child_process');
const planner=require('../planner/prepare.cjs'),native=require('../native-observation/prepare.cjs');
const original=path.resolve(__dirname,'../..'),repo=path.resolve(original,'../..'),game=path.dirname(original);
const isNative=process.argv.includes('--native'),dest=path.resolve(process.argv[2]),source=path.join(dest,isNative?'source-native-combo':'source-combo');
if(fs.existsSync(dest))throw Error('Fresh destination required');
fs.mkdirSync(source,{recursive:true});
for(const ent of fs.readdirSync(original,{withFileTypes:true}))if(ent.isFile()&&/\.(cpp|hpp|inc|cmake|json|txt)$/.test(ent.name))fs.copyFileSync(path.join(original,ent.name),path.join(source,ent.name));
for(const sub of ['vendor','shims','tests','_deps'])fs.cpSync(path.join(original,sub),path.join(source,sub),{recursive:true});
let cmake=fs.readFileSync(path.join(source,'CMakeLists.txt'),'utf8');
cmake=planner.replaceOnce(cmake,'get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)',`set(REPOSITORY_ROOT "${repo.replaceAll('\\','/')}")`);fs.writeFileSync(path.join(source,'CMakeLists.txt'),cmake);
if(isNative)native.apply(source);
planner.apply(source);
// Independent family generators intentionally share the baseline CLI anchor.
// Adapt only the in-memory dynamics generator to extend the existing chain;
// leave every standalone generator and its previously frozen candidate intact.
const Module=require('node:module'),dynFile=require.resolve('../dynamics/prepare.cjs');
let dynCode=fs.readFileSync(dynFile,'utf8');
dynCode=planner.replaceOnce(dynCode,"worker=replaceOnce(worker,'      if(option==\"--tracking=baseline\")'", "worker=replaceOnce(worker,'      else if(option==\"--tracking=baseline\")'");
dynCode=planner.replaceOnce(dynCode,'`      if(option=="--dynamics=cv")','`      else if(option=="--dynamics=cv")');
const dynModule=new Module(dynFile,module);dynModule.filename=dynFile;dynModule.paths=module.paths;dynModule._compile(dynCode,dynFile);dynModule.exports.apply(source);
const python=process.env.WHUGA_PYTHON||'C:/Program Files/WindowsApps/OpenAI.CodexPrimaryRuntime.v26-1201-1055-0_26.1201.1055.0_x64__3k8sg7r9htsxt/dependencies/python/python.exe';
const motion=path.join(game,'开发记录/自瞄总评_20261202/motion');
for(const script of ['apply-health.py','apply-radius.py']){const r=spawnSync(python,[path.join(motion,script),source],{windowsHide:true,encoding:'utf8'});assertRun(r,script);}
if(isNative){
  // The native Jacobian still maps the pose derivative through XYZ -> YPD.
  // Extend the geometry derivative first; retain that original coordinate map.
  const dyn=path.join(source,'dynamics_candidate.cmake');let text=fs.readFileSync(dyn,'utf8');
  text=text.replaceAll('return H_armor_xyza;','return H_armor_ypda * H_armor_xyza;');fs.writeFileSync(dyn,text);
  let worker=fs.readFileSync(path.join(source,'worker.cpp'),'utf8');
  worker=planner.replaceOnce(worker,'      const std::string option=argv[i];',`      const std::string option=argv[i];
      if(option=="--measurement=pixel"||option=="--association=mahalanobis")
        throw std::runtime_error("native YPD forbids Cartesian pixel covariance and Cartesian Mahalanobis association without a coordinate transform");`);
  fs.writeFileSync(path.join(source,'worker.cpp'),worker);
}
const controller=require('../planner/prepare-controller.cjs').generate();fs.writeFileSync(path.join(dest,'controller-sequence.cjs'),controller);
const info={schema:'combo-source-freeze-v1',native:isNative,source,createdAt:new Date().toISOString(),families:['health','radius','observation','planner','dynamics'],
  nativeRejected:isNative?['--measurement=pixel','--association=mahalanobis']:[],files:planner.snapshot(source)};
fs.writeFileSync(path.join(dest,'source-manifest.json'),JSON.stringify(info,null,2)+'\n');
const build=`@echo off\r\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\Common7\\Tools\\VsDevCmd.bat" -no_logo -arch=amd64\r\nif errorlevel 1 exit /b 1\r\nset VSLANG=1033\r\ncmake -S "${source}" -B "${path.join(dest,'build')}" -G Ninja -DCMAKE_BUILD_TYPE=Release -DWHUGA_RESEARCH_OBSERVATION=ON "-DGAME_RUNTIME_DIR=${path.join(dest,'bin')}"\r\nif errorlevel 1 exit /b 1\r\ncmake --build "${path.join(dest,'build')}" --target whuga-autoaim-game -j 2\r\nexit /b %errorlevel%\r\n`;
fs.writeFileSync(path.join(dest,'build.cmd'),build);console.log(JSON.stringify({dest,source,native:isNative}));
function assertRun(r,label){if(r.error||r.status!==0)throw Error(label+': '+r.error+' '+r.stdout+' '+r.stderr);}
