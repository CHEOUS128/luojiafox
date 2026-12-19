"""Read-only source drift / attachment integrity / git apply --check checks."""
import argparse, hashlib, json, subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--repo',required=True);p.add_argument('--out',required=True)
a=p.parse_args(); repo=Path(a.repo).resolve(); here=Path(__file__).resolve().parent
sha=lambda f:hashlib.sha256(f.read_bytes()).hexdigest()
manifest=json.loads((here/'candidate-manifest.json').read_text(encoding='utf-8-sig'))
source=repo/'autoaim/my_lf_INF_20261025'; checks=[]
for row in manifest['files']:
    candidate=here/'candidate/autoaim/my_lf_INF_20261025'/row['path']
    assert sha(candidate)==row['candidateSha256'], 'attachment drift: '+row['path']
    original=source/row['path']
    if row['new']: assert not original.exists(), 'already applied or drifted: '+row['path']
    else: assert sha(original)==row['originalSha256'], 'source drift: '+row['path']
    checks.append(row['path'])
patch=here/'A1-frame-slot-candidate.patch'
assert sha(patch)=='5c9893dd791e92fdd12e4b0c5b84208d0dd8622bfc47af956bc231f1c698e866'
run=subprocess.run(['git','apply','--check',str(patch)],cwd=repo,capture_output=True,text=True)
assert run.returncode==0,run.stderr
report={'passed':True,'files':checks,'patchSha256':sha(patch),'patchApplicable':True,
        'appliedToOriginal':False,'fullCudaEntryCompiled':False,'fullEntryRuntime':False,
        'note':'Read-only check, no source write and no official environment execution.'}
Path(a.out).write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=True))
