"""Restore selected immutable research stages using stdlib Python, without executing them."""
from pathlib import Path,PurePosixPath
import argparse,gzip,hashlib,io,json,os,tarfile

class PartsReader(io.RawIOBase):
    def __init__(self,paths):self.paths=iter(paths);self.current=None
    def readable(self):return True
    def read(self,n=-1):
        chunks=[];remaining=n
        while remaining!=0:
            if self.current is None:
                try:self.current=next(self.paths).open('rb')
                except StopIteration:break
            data=self.current.read(-1 if remaining<0 else remaining)
            if not data:self.current.close();self.current=None;continue
            chunks.append(data)
            if remaining>0:remaining-=len(data)
        return b''.join(chunks)
    def readinto(self,b):
        data=self.read(len(b));b[:len(data)]=data;return len(data)

def digest(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def main():
    root=Path(__file__).resolve().parents[1]
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive',type=Path,default=root/'开发记录/自瞄研究/原始归档')
    parser.add_argument('--destination',type=Path,default=Path(os.environ.get('LOCALAPPDATA',str(Path.home())))/'luojiafox/whugamaster/research-restored-20261203')
    parser.add_argument('--stage',action='append',help='Original stage folder name; repeat to select multiple')
    parser.add_argument('--verify-only',action='store_true')
    args=parser.parse_args();archive=args.archive.resolve();destination=args.destination.resolve()
    manifest=json.loads((archive/'归档清单.json').read_text(encoding='utf-8-sig'))
    assert manifest['verified'] and manifest['schema']=='whuga-unified-research-archive-v1'
    idx=archive/manifest['pathIndex']['file'];assert idx.parent==archive and digest(idx)==manifest['pathIndex']['sha256']
    with gzip.open(idx,'rt',encoding='utf-8') as stream:index=json.load(stream)
    known={s['stage'] for s in index['stages']};selected=set(args.stage or known);assert selected<=known,'Unknown stage'
    rows=[r for r in index['files'] if r['stage'] in selected];targets={}
    for row in rows:
        relative=PurePosixPath(row['path']);assert not relative.is_absolute() and '..' not in relative.parts
        target=destination/Path(*relative.parts);assert target.resolve().is_relative_to(destination)
        assert not any(p.is_symlink() for p in [target,*target.parents]),'Symlink destinations are not supported'
        physical=Path('\\\\?\\'+str(target)) if os.name=='nt' and not str(target).startswith('\\\\?\\') else target
        if physical.exists():assert physical.is_file() and digest(physical)==row['sha256'],'Existing file differs: '+str(target)
        targets.setdefault(row['sha256'],[]).append((physical,row['bytes']))
    parts=[]
    for row in manifest['parts']:
        file=archive/row['file'];assert file.parent==archive and file.stat().st_size==row['bytes'] and digest(file)==row['sha256'];parts.append(file)
    seen=set();restored=0
    with tarfile.open(fileobj=PartsReader(parts),mode='r|gz') as tar:
        for member in tar:
            pieces=member.name.split('/');assert member.isfile() and len(pieces)==2 and pieces[0]=='objects'
            key=pieces[1];assert len(key)==64 and all(c in '0123456789abcdef' for c in key) and key not in seen
            stream=tar.extractfile(member);h=hashlib.sha256();sinks=[]
            try:
                if key in targets and not args.verify_only:
                    for target,size in targets[key]:
                        assert size==member.size
                        if not target.exists():target.parent.mkdir(parents=True,exist_ok=True);sinks.append((target,target.open('xb')))
                while True:
                    data=stream.read(1024*1024)
                    if not data:break
                    h.update(data)
                    for _,sink in sinks:sink.write(data)
            finally:
                for _,sink in sinks:sink.close()
            assert h.hexdigest()==key,'Object checksum mismatch';seen.add(key);restored+=len(sinks)
    assert set(targets)<=seen
    if not args.verify_only:
        for key,entries in targets.items():
            for target,size in entries:assert target.stat().st_size==size and digest(target)==key
    print(json.dumps({'verifiedObjects':len(seen),'selectedFiles':len(rows),'restoredFiles':restored,
        'destination':str(destination),'verifyOnly':args.verify_only,'newProjectileEmissions':0},ensure_ascii=False))

if __name__=='__main__':main()
