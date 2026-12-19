"""Assemble completed single-variant runs without losing raw shot evidence."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import shutil

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('baseline');p.add_argument('candidate');p.add_argument('comparison');p.add_argument('output')
args=p.parse_args();out=Path(args.output);out.mkdir(parents=True,exist_ok=True)
before=json.loads((Path(args.baseline)/'summary.json').read_text(encoding='utf-8'))
after=json.loads((Path(args.candidate)/'summary.json').read_text(encoding='utf-8'))
comparison=json.loads(Path(args.comparison).read_text(encoding='utf-8'))
assert before['projectileRule']==after['projectileRule']
assert comparison['shots']==before['variants']['baseline']['shots']==after['variants']['candidate']['shots']
def sha(file):return hashlib.sha256(Path(file).read_bytes()).hexdigest()
variants={};files=[]
for name,source,summary in [('baseline',Path(args.baseline),before),('candidate',Path(args.candidate),after)]:
    variant=dict(summary['variants'][name]);raw=source/(name+'.jsonl')
    assert sha(raw)==variant['jsonlSha256']
    packed=out/(name+'.jsonl.gz')
    with raw.open('rb') as r,packed.open('wb') as w:
        with gzip.GzipFile(filename='',mode='wb',fileobj=w,mtime=0) as z:shutil.copyfileobj(r,z)
    csv=out/(name+'-shots.csv');shutil.copyfile(source/(name+'-shots.csv'),csv)
    snapshot=out/'frozen'/('aim-control-'+name+'.cjs');snapshot.parent.mkdir(exist_ok=True)
    shutil.copyfile(source/'frozen'/('aim-control-'+name+'.cjs'),snapshot)
    assert sha(snapshot)==variant['controllerSha256']
    variant.update(jsonl=packed.name,csv=csv.name,controller=snapshot.relative_to(out).as_posix(),compressedJsonlSha256=sha(packed))
    variants[name]=variant
    for job in summary['jobs']:
        if job['variant']!=name:continue
        destination=out/'reports'/Path(job['report']).name;destination.parent.mkdir(exist_ok=True)
        shutil.copyfile(job['report'],destination)
    source_snapshot=source/'frozen'/'source'
    if source_snapshot.is_dir():shutil.copytree(source_snapshot,out/'frozen'/('source-'+name),dirs_exist_ok=True)
    for file in [packed,csv,snapshot]:files.append(dict(file=file.relative_to(out).as_posix(),bytes=file.stat().st_size,sha256=sha(file)))
groups=[]
for c in comparison['conditions']:
    m,s,d,r,delay=c['condition']
    groups.append(dict(targetMotion=m,shooterMotion=s,distance=d,targetRole=r,delayTicks=delay,runs=c['runs'],shotsPerVersion=c['shots'],
                       baselineHits=c['beforeHits'],candidateHits=c['afterHits'],baselineRate=c['beforeRate'],candidateRate=c['afterRate'],
                       difference=c['difference'],differenceLow95=c['bootstrap95'][0],differenceHigh95=c['bootstrap95'][1]))
import csv
with (out/'comparison-groups.csv').open('w',encoding='utf-8-sig',newline='') as stream:
    writer=csv.DictWriter(stream,fieldnames=list(groups[0]));writer.writeheader();writer.writerows(groups)
shutil.copyfile(args.comparison,out/'comparison.json')
all_jobs=before['jobs'] if Path(args.baseline).resolve()==Path(args.candidate).resolve() else before['jobs']+after['jobs']
summary=dict(schema='whuga-milestone-original-input-acceptance-v1',inputContract='competition-observation-v1',variant='both',
             projectileRule=before['projectileRule'],inheritMotion=before['inheritMotion'],variants=variants,comparison=comparison,conditions=groups,
             sourceFiles=before['sourceFiles'],candidateSourceFiles=after['sourceFiles'],jobs=all_jobs,files=files,
             accounting='Fresh 10000 actual projectiles per version, 20000 total. Calibration and historical evidence are separate. Zero-damage diagnostic shadows are not counted.',
             limits=before['limits'])
(out/'summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps(dict(output=str(out),baseline=variants['baseline']['shots'],candidate=variants['candidate']['shots'],hits=[variants[v]['hits'] for v in variants],files=files),ensure_ascii=False))
