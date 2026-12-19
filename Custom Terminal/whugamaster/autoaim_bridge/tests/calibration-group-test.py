"""Synthetic rejection test only; not game accuracy evidence."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

directory=Path(tempfile.mkdtemp(prefix='whuga-calibration-groups-'))
names=['uncertaintyNorm','aimYawNorm','aimPitchNorm','observationAge','innovationNorm','switchRecency','speedFlightNorm','turnRateAbs']
rows=[]
for split,count in [('train',600),('validation',400),('test',400)]:
    for group in range(2):
        for shot in range(count//2):
            rows.append(dict(split=split,runId=f'{split}-{group}',hit=group==0,
                             scene='stationary',shooterMotion='stationary' if group==0 else 'lateral',
                             distance=5,delayTicks=0,targetRole=3,observationProfile='synthetic-only',
                             projectileSpeed=22,gravity=9.7833,
                             quality=dict(featureNames=names,features=[0]*8,inputProfile='synthetic-only',
                                          trackingMode='baseline',workerBuild='synthetic-only',motionGate=True)))
source=directory/'shots.jsonl';source.write_text('\n'.join(map(json.dumps,rows))+'\n',encoding='utf-8')
profile=directory/'profile.json';report=directory/'report.json'
subprocess.run([sys.executable,str(Path(__file__).with_name('calibrate-hit-rate.py')),str(source),
                '--output',str(profile),'--report',str(report),'--profile-id','synthetic-group-rejection'],check=True)
result=json.loads(report.read_text(encoding='utf-8'));model=json.loads(profile.read_text(encoding='utf-8'))
assert result['results']['test']['ece']<1e-10
assert result['supportedHeldout']['count']==400
assert 'supported_motion_condition_error_above_0.10' in result['reasons']
assert result['accepted'] is False and model['validated'] is False
assert len(result['heldoutGroups']['motion'])==2
assert all(g['absoluteMeanError']>.49 for g in result['heldoutGroups']['motion'])
assert model['conditions']['inputProfile']=='synthetic-only'
assert model['conditions']['projectileRule']=='world-fixed-no-motion'
for index,row in enumerate(rows):
    row['inheritMotion']=index%2==0
source.write_text('\n'.join(map(json.dumps,rows))+'\n',encoding='utf-8')
subprocess.run([sys.executable,str(Path(__file__).with_name('calibrate-hit-rate.py')),str(source),
                '--output',str(profile),'--report',str(report),'--profile-id','synthetic-mixed-rules'],check=True)
mixed=json.loads(report.read_text(encoding='utf-8'))
assert 'mixed_algorithm_condition_projectileRule' in mixed['reasons'] and mixed['accepted'] is False
print('Synthetic calibration grouped-rejection contract passed; global ECE=0 cannot approve conflicting motion groups.')
