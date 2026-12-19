"""Read-only integrity check; no build, no connection, no external tool required."""
from pathlib import Path
import hashlib, json, argparse

parser=argparse.ArgumentParser()
parser.add_argument('--strict-local',action='store_true',help='Also require the eight local IDE/backup files omitted from Git')
args=parser.parse_args()

root=Path(__file__).resolve().parents[2]
def sha(path): return hashlib.sha256(path.read_bytes()).hexdigest()
manifest=json.loads((root/'2026_infantry/archive-manifest.json').read_text(encoding='utf-8'))
failed=[]
optional_missing=0
for path,meta in manifest['files'].items():
    actual=root/'2026_infantry'/path
    if not actual.is_file() and meta.get('local_only') and not args.strict_local:
        optional_missing+=1
        continue
    if not actual.is_file() or sha(actual)!=meta['sha256']: failed.append('2026:'+path)
firmware=root/'2027_infantry/lower-machine/04balance_firmware_review'
source=json.loads((firmware/'upstream-source.json').read_text(encoding='utf-8'))
for path,meta in source['files'].items():
    actual=firmware/path
    if not actual.is_file() or sha(actual)!=meta['installed_sha256']: failed.append('firmware:'+path)
wire='2027_infantry/autoaim/my_lf_INF_20261025/io/video_sender/aim_video_wire.hpp'
terminal='Custom Terminal/luojiamaster/源码/src/video/aim_video_wire.hpp'
if sha(root/wire)!=sha(root/terminal): failed.append('wire header copies differ')
visible={p.name for p in root.iterdir() if p.is_dir() and not p.name.startswith('.')}
if visible!={'2026_infantry','2027_infantry','Custom Terminal'}: failed.append('unexpected top-level directories:'+str(visible))
if failed: raise SystemExit('\n'.join(failed))
print(json.dumps({'archive_files':len(manifest['files']),'upstream_files':len(source['files']),
 'optional_local_files_absent':optional_missing,
 'upstream_unchanged':sum(x['original_sha256']==x['installed_sha256'] for x in source['files'].values()),
 'wire_copies_equal':True,'visible_directories':sorted(visible),'passed':True},ensure_ascii=False,indent=2))
