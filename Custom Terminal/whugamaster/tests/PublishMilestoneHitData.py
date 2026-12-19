"""Publish checked experiment evidence under repository-relative data paths."""
import argparse
import csv
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import zipfile

p=argparse.ArgumentParser(description=__doc__);p.add_argument('task');p.add_argument('output');a=p.parse_args()
task=Path(a.task).resolve();root=Path(a.output).resolve();root.mkdir(parents=True,exist_ok=True)
sha=lambda file:hashlib.sha256(Path(file).read_bytes()).hexdigest()
names={
    'old':'02_原输入_旧弹丸规则_20000发',
    'oldCalibration':'03_原规则校准_14700发',
    'new':'04_原输入_继承规则_20000发',
    'newCalibration':'05_继承规则校准_14700发',
    'physics':'06_物理规则配对_复用数据',
    'exploration':'07_探索与失败试验',
}
for key,source in [('old','final-original-rules-data'),('oldCalibration','original-rules-calibration-data'),('new','final-inherited-rules-data'),('newCalibration','inherited-rules-calibration-data')]:
    destination=root/names[key];assert destination.parent==root
    shutil.copytree(task/source,destination,dirs_exist_ok=True)
    summary=json.loads((destination/'summary.json').read_text(encoding='utf-8'))
    if 'variants' in summary:
        for variant,record in summary['variants'].items():
            raw=destination/record['jsonl'];hasher=hashlib.sha256();count=0
            with gzip.open(raw,'rb') as stream:
                for line in stream:count+=bool(line.strip());hasher.update(line)
            assert count==record['shots']==10000 and hasher.hexdigest()==record['jsonlSha256']
            with (destination/record['csv']).open(encoding='utf-8-sig',newline='') as stream:assert sum(1 for _ in csv.DictReader(stream))==count
    else:
        with (destination/'calibration-shots.csv').open(encoding='utf-8-sig',newline='') as stream:assert sum(1 for _ in csv.DictReader(stream))==summary['totalShots']==14700
        with (destination/'posthoc-calibration-shots.csv').open(encoding='utf-8-sig',newline='') as stream:
            posthoc=list(csv.DictReader(stream));assert len(posthoc)==14700
            assert all(row['recordedProbability']=='' for row in posthoc)

# Explicit physics comparison reuses existing baseline data; no extra shots.
physics=root/names['physics'];physics.mkdir(exist_ok=True)
comparison=json.loads((task/'physics-rule-comparison/comparison.json').read_text(encoding='utf-8'))
variants={}
for variant,source_key,label in [('baseline','old','旧弹丸规则'),('candidate','new','继承运动规则')]:
    source=root/names[source_key];summary=json.loads((source/'summary.json').read_text(encoding='utf-8'))
    record=dict(summary['variants']['baseline'])
    with (source/record['csv']).open(encoding='utf-8-sig',newline='') as stream:rows=list(csv.DictReader(stream))
    for row in rows:row['variant']=variant
    detail=physics/(variant+'-shots.csv')
    with detail.open('w',encoding='utf-8',newline='') as stream:
        writer=csv.DictWriter(stream,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
    record.update(label=label,csv=detail.name,jsonl='../'+names[source_key]+'/'+record['jsonl'],controller='../'+names[source_key]+'/'+record['controller'])
    variants[variant]=record
groups=[]
for condition in comparison['conditions']:
    m,s,d,r,delay=condition['condition']
    groups.append(dict(targetMotion=m,shooterMotion=s,distance=d,targetRole=r,delayTicks=delay,runs=condition['runs'],shotsPerVersion=condition['shots'],
                       baselineHits=condition['beforeHits'],candidateHits=condition['afterHits'],baselineRate=condition['beforeRate'],candidateRate=condition['afterRate'],
                       difference=condition['difference'],differenceLow95=condition['bootstrap95'][0],differenceHigh95=condition['bootstrap95'][1]))
with (physics/'comparison-groups.csv').open('w',encoding='utf-8-sig',newline='') as stream:
    writer=csv.DictWriter(stream,fieldnames=list(groups[0]));writer.writeheader();writer.writerows(groups)
(physics/'comparison.json').write_text(json.dumps(comparison,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
(physics/'summary.json').write_text(json.dumps(dict(schema='whuga-milestone-original-input-acceptance-v1',comparisonKind='public-projectile-physics-rule',
    variants=variants,conditions=groups,comparison=comparison,reusesExistingShots=True,additionalEmittedShots=0,
    accounting='Reuses old/new baseline suites of 10000 shots each. This comparison is not additional emissions and is not pure algorithm improvement.'),ensure_ascii=False,indent=2)+'\n',encoding='utf-8')

# Exploratory successes and failures are retained independently and deduplicated.
exploration=root/names['exploration'];exploration.mkdir(exist_ok=True);(exploration/'raw').mkdir(exist_ok=True)
experiments=[]
for name in ['old','new']:experiments.append(('initial-self-'+name,task/'probe'/(name+'.jsonl')))
for variant in ['baseline','candidate']:experiments.append(('smoke-'+variant,task/'smoke-matrix'/(variant+'.jsonl')))
for blend in ['0','0.3','1']:
    for variant in ['baseline','candidate']:experiments.append(('blend-'+blend+'-'+variant,task/'controller-sweep'/('blend-'+blend)/(variant+'.jsonl')))
for name in ['self-off','self-on','target-off','target-on']:experiments.append(('test-physics-'+name,task/'physics-probe'/(name+'.jsonl')))
for name in ['off-reproduction-1000','on-self-100']:experiments.append(('production-'+name,task/'production-physics-probe'/(name+'.jsonl')))
catalog=[];details=[]
for name,file in experiments:
    rows=[json.loads(line) for line in file.read_text(encoding='utf-8-sig').splitlines() if line.strip()]
    packed=exploration/'raw'/(name+'.jsonl.gz')
    with file.open('rb') as r,packed.open('wb') as w:
        with gzip.GzipFile(filename='',mode='wb',fileobj=w,mtime=0) as z:shutil.copyfileobj(r,z)
    catalog.append(dict(experiment=name,shots=len(rows),hits=sum(row['hit'] for row in rows),file=packed.relative_to(exploration).as_posix(),sha256=sha(packed)))
    for row in rows:
        details.append(dict(variant=name,scene=row['scene'],shooterMotion=row.get('shooterMotion'),seed=row['seed'],shotId=row['shotId'],shotTime=row['shotTime'],hit=int(row['hit']),reason=row['reason'],
                            distance=row['distance'],targetRole=row['targetRole'],inheritMotion=row.get('inheritMotion',False),inputContract=row.get('inputContract')))
for name,rows in [('experiment-catalog.csv',catalog),('exploratory-shots.csv',details)]:
    with (exploration/name).open('w',encoding='utf-8',newline='') as stream:
        writer=csv.DictWriter(stream,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
with zipfile.ZipFile(exploration/'original-exploration-files.zip','w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as archive:
    for directory in ['probe','smoke-matrix','controller-sweep','physics-probe','production-physics-probe']:
        for file in sorted((task/directory).rglob('*')):
            if file.is_file() and file.suffix.lower() in ('.json','.jsonl','.log','.cs','.cjs','.txt'):archive.write(file,file.relative_to(task).as_posix())
(exploration/'summary.json').write_text(json.dumps(dict(schema='whuga-exploratory-shots-v1',shots=len(details),experiments=catalog,
    accounting='3140 actual exploratory/reproduction shots, deduplicated from per-case and aggregate JSONL. None are added to the formal 10000-shot suites. Failed controller trials remain visible.'),ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
assert len(details)==3140
manifest=dict(schema='whuga-milestone-fresh-data-publish-v1',formalAcceptanceShots=40000,calibrationShots=29400,exploratoryShots=len(details),freshUniqueShots=69400+len(details),physicsComparisonAdditionalShots=0,folders=names,files=[])
for folder in names.values():
    for file in sorted((root/folder).rglob('*')):
        if file.is_file():manifest['files'].append(dict(file=file.relative_to(root).as_posix(),bytes=file.stat().st_size,sha256=sha(file)))
(root/'本轮数据清单.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps(dict(output=str(root),freshUniqueShots=manifest['freshUniqueShots'],folders=names,files=len(manifest['files'])),ensure_ascii=True))
