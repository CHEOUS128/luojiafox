"""Lossless, content-deduplicated archive of the three immutable research stages."""
from pathlib import Path
import gzip, hashlib, io, json, tarfile
from concurrent.futures import ThreadPoolExecutor

ROOT=Path(__file__).resolve().parents[1]
if __import__('os').name=='nt' and not str(ROOT).startswith('\\\\?\\'):
    ROOT=Path('\\\\?\\'+str(ROOT))
OUT=ROOT/'开发记录/自瞄研究/原始归档'
NAMES=['自瞄研究_20261202','自瞄研究续作_20261202','自瞄总评_20261202']
def sha(p):
    with p.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def file_record(file):
    assert not file.is_symlink(),'Unexpected symlink '+str(file)
    return file,sha(file),file.stat().st_size

class SplitWriter:
    def __init__(self): self.parts=[];self.stream=None;self.size=0
    def write(self,data):
        total=len(data)
        while data:
            if self.stream is None or self.size==40*1024*1024:
                if self.stream:self.stream.close()
                target=OUT/f'研究原始记录.tar.gz.part{len(self.parts)+1:03d}'
                if target.exists():raise FileExistsError(target)
                self.parts.append(target);self.stream=target.open('wb');self.size=0
            take=min(len(data),40*1024*1024-self.size)
            self.stream.write(data[:take]);data=data[take:];self.size+=take
        return total
    def flush(self):
        if self.stream:self.stream.flush()
    def close(self):
        if self.stream:self.stream.close();self.stream=None

class PartsReader(io.RawIOBase):
    def __init__(self,paths):self.paths=iter(paths);self.current=None
    def readable(self):return True
    def read(self,n=-1):
        result=[];remaining=n
        while remaining!=0:
            if self.current is None:
                try:self.current=next(self.paths).open('rb')
                except StopIteration:break
            chunk=self.current.read(-1 if remaining<0 else remaining)
            if not chunk:self.current.close();self.current=None;continue
            result.append(chunk)
            if remaining>0:remaining-=len(chunk)
        return b''.join(result)
    def readinto(self,b):
        data=self.read(len(b));b[:len(data)]=data;return len(data)

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    assert not (OUT/'归档清单.json').exists(),'Archive already sealed'
    files=[];objects={};stage_rows=[]
    for name in NAMES:
        folder=ROOT/'开发记录'/name
        count=total=0
        paths=sorted(p for p in folder.rglob('*') if p.is_file())
        with ThreadPoolExecutor(max_workers=12) as pool:
            for file,digest,size in pool.map(file_record,paths):
                files.append({'stage':name,'path':file.relative_to(ROOT).as_posix(),'bytes':size,'sha256':digest})
                objects.setdefault(digest,file);count+=1;total+=size
        stage_rows.append({'stage':name,'files':count,'bytes':total})
        print(json.dumps(stage_rows[-1],ensure_ascii=False),flush=True)
    index={'schema':'whuga-unified-research-path-index-v1','stages':stage_rows,'files':files,
           'note':'Original bytes, paths and legacy manifests retained. Archive copies and replay add no emitted shots.'}
    index_path=OUT/'原路径与逐文件SHA.json.gz'
    with gzip.open(index_path,'wt',encoding='utf-8',compresslevel=6) as stream:json.dump(index,stream,ensure_ascii=False,separators=(',',':'))
    writer=SplitWriter()
    try:
        with gzip.GzipFile(fileobj=writer,mode='wb',compresslevel=6,mtime=0) as zipped:
            with tarfile.open(fileobj=zipped,mode='w|',format=tarfile.PAX_FORMAT) as tar:
                for digest,file in objects.items():
                    info=tarfile.TarInfo('objects/'+digest);info.size=file.stat().st_size;info.mode=0o644;info.mtime=0
                    with file.open('rb') as stream:tar.addfile(info,stream)
    finally:writer.close()
    print(json.dumps({'uniqueObjects':len(objects),'parts':len(writer.parts),'state':'verifying'}),flush=True)
    seen=set()
    with tarfile.open(fileobj=PartsReader(writer.parts),mode='r|gz') as tar:
        for member in tar:
            assert member.isfile() and member.name.startswith('objects/')
            digest=member.name.split('/')[1];assert digest in objects and digest not in seen
            stream=tar.extractfile(member);actual=hashlib.file_digest(stream,'sha256').hexdigest()
            assert actual==digest;seen.add(digest)
    assert seen==set(objects)
    # Sources must still be identical before the later move of expanded records.
    def verify_row(row):
        file=ROOT/row['path'];assert file.stat().st_size==row['bytes'] and sha(file)==row['sha256']
    with ThreadPoolExecutor(max_workers=12) as pool:list(pool.map(verify_row,files))
    result={'schema':'whuga-unified-research-archive-v1','verified':True,'originalFiles':len(files),
       'originalBytes':sum(r['bytes'] for r in files),'uniqueObjects':len(objects),'stages':stage_rows,
       'pathIndex':{'file':index_path.name,'sha256':sha(index_path)},
       'parts':[{'file':p.name,'bytes':p.stat().st_size,'sha256':sha(p)} for p in writer.parts],
       'restoreTool':'../../../tests/RestoreUnifiedAimResearch.py','newProjectileEmissions':0}
    (OUT/'归档清单.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in result.items() if k not in ('parts','stages')},ensure_ascii=False),flush=True)

if __name__=='__main__':main()
