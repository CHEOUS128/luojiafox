"""Preserve every calibration shot, including rows rejected by feature gates."""
import argparse
import csv
import gzip
import hashlib
import json
from pathlib import Path
import shutil

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('collection');p.add_argument('model');p.add_argument('report');p.add_argument('output')
args=p.parse_args();source=Path(args.collection);out=Path(args.output);out.mkdir(parents=True,exist_ok=True)
sha=lambda file:hashlib.sha256(Path(file).read_bytes()).hexdigest()
model=json.loads(Path(args.model).read_text(encoding='utf-8'))
report=json.loads(Path(args.report).read_text(encoding='utf-8'))
records=[];files=[];counts={}
for split in ['train','validation','test']:
    original=source/(split+'.jsonl');packed=out/(split+'.jsonl.gz')
    with original.open('rb') as r,packed.open('wb') as w:
        with gzip.GzipFile(filename='',mode='wb',fileobj=w,mtime=0) as z:shutil.copyfileobj(r,z)
    rows=[json.loads(line) for line in original.read_text(encoding='utf-8-sig').splitlines() if line.strip()]
    counts[split]=len(rows)
    for row in rows:
        q=row.get('quality') or {};o=row.get('output') or {}
        compact=dict(variant='calibration-'+split,split=split,scene=row.get('scene'),shooterMotion=row.get('shooterMotion'),distance=row.get('distance'),targetRole=row.get('targetRole'),
                     seed=row.get('seed'),runId=row.get('runId'),shotId=row.get('shotId'),shotTime=row.get('shotTime'),hit=int(row['hit']),reason=row.get('reason'),panel=row.get('panel'),
                     inputContract=row.get('inputContract'),projectileRule=row.get('projectileRule'),delayTicks=row.get('delayTicks'),observationTicks=row.get('observationTicks'),
                     yaw=row.get('yaw'),pitch=row.get('pitch'),tracking=o.get('status'),qualityValid=q.get('valid'),qualityReason=q.get('reason'))
        compact.update(zip(q.get('featureNames',[]),q.get('features') or []));records.append(compact)
    files.append(dict(file=packed.name,shots=len(rows),bytes=packed.stat().st_size,sha256=sha(packed),uncompressedSha256=sha(original)))
columns=list(dict.fromkeys(k for row in records for k in row))
detail=out/'calibration-shots.csv'
with detail.open('w',encoding='utf-8',newline='') as stream:
    writer=csv.DictWriter(stream,fieldnames=columns);writer.writeheader();writer.writerows(records)
for name,file in [('calibration-candidate.json',args.model),('calibration-report.json',args.report),('collection-all.json',source/'collection-all.json')]:shutil.copyfile(file,out/name)
collection=json.loads((source/'collection-all.json').read_text(encoding='utf-8'))
for job in collection['jobs']:
    report_file=Path(job['report']);destination=out/'reports'/report_file.name;destination.parent.mkdir(exist_ok=True);shutil.copyfile(report_file,destination)
if (source/'frozen').is_dir():shutil.copytree(source/'frozen',out/'frozen',dirs_exist_ok=True)
summary=dict(schema='whuga-calibration-evidence-v1',rawCounts=counts,totalShots=len(records),usableFeatureCounts=report['counts'],droppedRows=report['droppedRows'],
             accepted=report['accepted'],reasons=report['reasons'],conditions=model.get('conditions'),files=files,csv=detail.name,
             accounting='All actually emitted calibration shots remain in CSV and compressed JSONL, including invalid feature rows; these are separate from final 10000+10000 controller acceptance shots.')
(out/'summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps(dict(output=str(out),totalShots=len(records),rawCounts=counts,accepted=summary['accepted']),ensure_ascii=True))
