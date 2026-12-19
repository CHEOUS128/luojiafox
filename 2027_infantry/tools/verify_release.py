"""Verify the published tree and artifact bytes without running a match or GUI."""
import argparse,hashlib,json,subprocess,sys,tempfile
from pathlib import Path

parser=argparse.ArgumentParser()
parser.add_argument('--repo',type=Path,default=Path(__file__).resolve().parents[2])
args=parser.parse_args()
root=args.repo.resolve()
release=json.loads((root/'release.json').read_text(encoding='utf-8'))
version=(root/'VERSION').read_text(encoding='utf-8').strip()
assert release['version']==version and release['tag']=='v'+version,'release version mismatch'
for row in release['artifacts']:
    file=(root/row['path']).resolve()
    assert file.is_relative_to(root),row['path']
    assert file.is_file() and file.stat().st_size==row['bytes'],row['path']
    assert hashlib.sha256(file.read_bytes()).hexdigest()==row['sha256'],row['path']
subprocess.run([sys.executable,str(root/'2027_infantry/tools/verify_layout.py')],check=True)
subprocess.run([sys.executable,str(root/'Custom Terminal/luojiamaster/源码/tests/verify_desktop_release.py')],check=True)
with tempfile.TemporaryDirectory(prefix='luojiafox-release-') as temp:
    subprocess.run([sys.executable,str(root/'Custom Terminal/whugamaster/autoaim_bridge/migration/verify_relocated_handoff.py'),
                    '--repo',str(root),'--out',str(Path(temp)/'handoff.json')],check=True)
print(json.dumps({'release':version,'tag':release['tag'],'artifacts_verified':len(release['artifacts']),
                  'passed':True,'note':'Integrity/package check only; see per-platform validation and pending official acceptance.'},ensure_ascii=False))
