'use strict';
// Read-only end-of-campaign protection checks. Run only after CPU-exclusive
// measurements finish: hashing the production OpenCV DLL is intentional work.
// No compiler, game or worker is started, and no git state is changed.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {createHash}=require('node:crypto'),{spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'..');
function repositoryRoot(start){
  let current=start;
  while(!fs.existsSync(path.join(current,'.git'))){const parent=path.dirname(current);
    assert.notEqual(parent,current,'Could not find repository root');current=parent;}
  return current;
}
const repository=repositoryRoot(root),allowRelocation=process.argv.includes('--allow-relocation');
const option=(key,fallback)=>process.argv.find(a=>a.startsWith('--'+key+'='))?.slice(key.length+3)??fallback;
const normalized=p=>path.resolve(p).toLowerCase();
const relocatedPath=relative=>relative.startsWith('autoaim/')||relative==='autoaim'
  ?path.join('2026_infantry',relative):relative.startsWith('whugamaster/')||relative==='whugamaster'
  ?path.join('Custom Terminal',relative):relative;
const shaBytes=bytes=>createHash('sha256').update(bytes).digest('hex');
async function hash(file){
  const digest=createHash('sha256');let bytes=0;
  for await(const chunk of fs.createReadStream(file)){bytes+=chunk.length;digest.update(chunk);}
  return{sha256:digest.digest('hex'),bytes};
}
function inside(base,relative){
  const file=path.resolve(base,relative),rel=path.relative(path.resolve(base),file);
  assert.ok(rel&&!rel.startsWith('..')&&!path.isAbsolute(rel),'Manifest path stays inside declared root');return file;
}
function git(args){
  const result=spawnSync('git',['-c','core.quotepath=false',...args],{cwd:repository,encoding:'utf8',windowsHide:true,maxBuffer:8*1024*1024});
  assert.ifError(result.error);assert.equal(result.status,0,result.stderr);return result.stdout.trim();
}
const allowedShared=new Set(['autoaim_bridge/worker.cpp','autoaim_bridge/CMakeLists.txt',
  'autoaim_bridge/game_tracking.cmake','autoaim_bridge/game_innovation.cmake','autoaim_bridge/game_quality.hpp']);
async function main(manifestFile,output){
  const manifestBytes=fs.readFileSync(manifestFile),baseline=JSON.parse(manifestBytes.toString('utf8').replace(/^\uFEFF/,''));
  assert.equal(baseline.schema,'whuga-aim-research-baseline-v1');
  if(allowRelocation){
    assert.equal(path.relative(baseline.repository,baseline.project).replace(/\\/g,'/'),'whugamaster','Frozen baseline project identity');
    assert.equal(path.relative(repository,root).replace(/\\/g,'/'),'Custom Terminal/whugamaster','Explicit supported layout');
  }else{
    assert.equal(normalized(baseline.project),normalized(root));assert.equal(normalized(baseline.repository),normalized(repository));
  }
  assert.equal(baseline.gitTrackedDiffAtCapture,'','Baseline original checkout was captured clean');
  const failures=[],artifacts=[],vendorFiles=[],archivalCopies=[],gitChecks=[];
  const check=async(label,fn)=>{try{return await fn();}catch(error){failures.push({check:label,error:error.message});return null;}};
  for(const item of baseline.artifacts){
    const relative=item.path.replace(/\\/g,'/'),expected=item.current;
    if(expected===null){
      assert.equal(item.head,null,'An absent baseline entry must also be absent from captured HEAD');
      assert.equal(allowedShared.has(relative),false,'No shared-source exception may erase an absence assertion');
      const exists=fs.existsSync(inside(root,relative));
      artifacts.push({path:relative,allowedExperimentalSharedSource:false,expected:null,expectedAbsent:true,
        actual:exists?{exists:true}:null,matches:!exists});
      if(exists)failures.push({check:'artifact '+relative,error:'File was absent at baseline and must remain absent'});
      continue;
    }
    assert.ok(expected&&/^[a-f0-9]{64}$/i.test(expected.sha256),'Baseline has expected bytes: '+relative);
    const actual=await check('artifact '+relative,()=>hash(inside(root,relative)));
    const allowed=allowedShared.has(relative),matches=actual&&actual.sha256===expected.sha256&&actual.bytes===expected.bytes;
    artifacts.push({path:relative,allowedExperimentalSharedSource:allowed,expected,actual,matches:!!matches});
    if(actual&&!matches&&!allowed)failures.push({check:'artifact '+relative,error:'Protected file changed from captured baseline'});
  }
  for(const name of allowedShared)assert.ok(artifacts.some(r=>r.path===name),'Every exception is an explicitly captured shared source');
  // CMake's pinned AUTOAIM_ROOT is vendor/luojiafox_autoaim; metadata remains
  // one directory above the actual snapshot sources.
  const vendorContainer=path.join(root,'autoaim_bridge','vendor'),vendorRoot=path.join(vendorContainer,'luojiafox_autoaim'),
    vendorManifestFile=path.join(vendorContainer,'source-manifest.json');
  const upstream=JSON.parse(fs.readFileSync(vendorManifestFile,'utf8').replace(/^\uFEFF/,''));
  assert.equal(upstream.source,baseline.vendor.source);assert.equal(upstream.commit,baseline.vendor.sourceCommit);
  assert.equal(upstream.files.length,32);assert.equal(baseline.vendor.declaredFileCount,32);assert.equal(baseline.vendor.files.length,32);
  const expectedPaths=new Map(baseline.vendor.files.map(f=>[f.path,f.expectedSha256]));
  assert.equal(expectedPaths.size,32,'Frozen upstream paths are unique');
  assert.ok(expectedPaths.has('configs/standard3.yaml'),'Public original configuration is explicitly protected');
  for(const item of upstream.files){
    assert.equal(item.sha256,expectedPaths.get(item.path),'Upstream manifest identity');
    const vendor=await check('vendor '+item.path,()=>hash(inside(vendorRoot,item.path)));
    const original=await check('original '+item.path,()=>hash(inside(path.join(repository,allowRelocation?relocatedPath(upstream.source):upstream.source),item.path)));
    const vendorMatches=vendor?.sha256===item.sha256,originalMatches=original?.sha256===item.sha256;
    vendorFiles.push({path:item.path,expectedSha256:item.sha256,vendorSha256:vendor?.sha256??null,
      originalSha256:original?.sha256??null,vendorMatches,originalMatches});
    if(vendor&&!vendorMatches)failures.push({check:'vendor '+item.path,error:'Frozen vendor source changed'});
    if(original&&!originalMatches)failures.push({check:'original '+item.path,error:'Original competition source differs from frozen upstream bytes'});
  }
  for(const item of baseline.archivalByteCopies??[]){
    const actual=await check('archived runtime '+item.copy,()=>hash(inside(path.dirname(manifestFile),item.copy)));
    const matches=actual?.sha256===item.sha256&&actual?.bytes===item.bytes;archivalCopies.push({...item,actual,matches});
    if(actual&&!matches)failures.push({check:'archived runtime '+item.copy,error:'Historical baseline executable copy changed'});
  }
  for(const scope of ['autoaim','whugamaster/autoaim_bridge/vendor']){
    if(allowRelocation){
      // A rename makes the old git diff scopes report deletions. Compare every
      // historical blob to its mapped current file instead; do not rewrite the
      // frozen manifest or pretend the old index/worktree checks still apply.
      const entries=git(['ls-tree','-r','-z',baseline.baselineCommit,'--',scope]).split('\0').filter(Boolean);
      const rows=[];
      for(const entry of entries){
        const match=/^\d+ blob ([a-f0-9]+)\t(.+)$/.exec(entry);assert.ok(match,'Historical tree contains regular blobs');
        const relative=relocatedPath(match[2]),file=path.join(repository,relative);
        const actual=await check('relocated blob '+match[2],()=>git(['hash-object','--path='+relative,file]));
        rows.push({historicalPath:match[2],currentPath:relative,expected:match[1],actual,matches:actual===match[1]});
      }
      const mismatches=rows.filter(row=>!row.matches);
      gitChecks.push({scope,currentScope:relocatedPath(scope),kind:'relocated baseline blob comparison',
        checkedFiles:rows.length,mismatches,empty:mismatches.length===0,indexChecked:false});
      if(mismatches.length)failures.push({check:scope+' mapped baseline bytes',error:'Mapped files differ from captured historical blobs',paths:mismatches});
      continue;
    }
    const commands=[['working diff',['diff','--no-ext-diff','--name-only','--',scope]],
      ['staged diff',['diff','--cached','--no-ext-diff','--name-only','--',scope]],
      ['baseline diff',['diff','--no-ext-diff','--name-only',baseline.baselineCommit,'--',scope]],
      ['untracked/working status',['status','--porcelain=v1','--untracked-files=all','--',scope]]];
    for(const [kind,args]of commands){
      const text=await check(scope+' '+kind,()=>git(args));gitChecks.push({scope,kind,args,output:text,empty:text===''});
      if(text)failures.push({check:scope+' '+kind,error:'Protected directory has git changes',paths:text});
    }
  }
  const normalPaths=['whugamaster.exe',...artifacts.filter(a=>a.path.startsWith('autoaim_bridge/bin/')).map(a=>a.path)];
  assert.ok(normalPaths.includes('autoaim_bridge/bin/whuga-autoaim-game.exe')&&normalPaths.includes('autoaim_bridge/bin/planner-standard3.yaml'));
  const report={schema:'whuga-research-final-protection-v1',executedAt:new Date().toISOString(),passed:failures.length===0,
    layoutMode:allowRelocation?'explicit-2026-archive-and-custom-terminal-map':'original-layout',
    historicalManifestRewritten:false,indexChecksEquivalentToOriginal:!allowRelocation,
    historicalTrackedBlobsOnly:allowRelocation,
    baselineManifest:path.resolve(manifestFile),baselineManifestSha256:shaBytes(manifestBytes),baselineCommit:baseline.baselineCommit,
    currentHead:git(['rev-parse','HEAD']),currentBranch:git(['branch','--show-current']),
    checkerSha256:shaBytes(fs.readFileSync(__filename)),newEmissions:0,workerRuns:0,cppBuilds:0,
    protectedArtifactCount:artifacts.filter(a=>!a.allowedExperimentalSharedSource).length,
    protectedByteHashedArtifactCount:artifacts.filter(a=>!a.allowedExperimentalSharedSource&&!a.expectedAbsent).length,
    protectedAbsenceCount:artifacts.filter(a=>a.expectedAbsent).length,
    allowedSharedSourceCount:allowedShared.size,normalPaths,artifacts,vendorFiles,archivalCopies,gitChecks,failures,
    limitations:[allowRelocation?'Mapped historical tracked blobs are compared with current files; old index/worktree diff checks are not claimed equivalent.':'The whole tracked autoaim directory is checked by git against worktree/index and captured commit.',
      'Exact original/vendor byte hashes cover the 32 declared core files including standard3.yaml.',
      'Ignored or unrecorded files outside those lists are not claimed to have a historical full-directory byte snapshot.',
      ...(allowRelocation?['Mapped comparisons cover files listed in the historical tree, not additional files absent from that tree.']:[]),
      'This read-only check does not execute production binaries or validate the original CUDA entry.']};
  if(output){assert.ok(!fs.existsSync(output),'Use a new protection report path');fs.mkdirSync(path.dirname(path.resolve(output)),{recursive:true});fs.writeFileSync(output,JSON.stringify(report,null,2)+'\n');}
  console.log(JSON.stringify({passed:report.passed,protectedArtifactCount:report.protectedArtifactCount,
    allowedSharedSourceCount:report.allowedSharedSourceCount,vendorAndOriginalPairs:vendorFiles.length,
    gitChecks:gitChecks.length,failures:failures.length,newEmissions:0}));return report;
}
if(require.main===module){
  const manifest=path.resolve(option('manifest',path.join(root,'开发记录','自瞄研究_20261202','baseline-manifest.json'))),
    output=option('output',null);
  main(manifest,output).then(report=>{if(!report.passed)process.exitCode=1;}).catch(error=>{console.error(error.stack);process.exitCode=1;});
}
module.exports={main};
