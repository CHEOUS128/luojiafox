"""Record reconstruction equivalent to geometry-features.cjs, no engine inputs."""
import json
import math
from pathlib import Path

EXTRA=['estimatedRange','observedPanelWidth','observedPanelHeight','plannedFutureSeconds','estimatedIncidenceCos']
def finite(x):return isinstance(x,(int,float)) and not isinstance(x,bool) and math.isfinite(x)
def vector(x):return isinstance(x,list) and len(x)==3 and all(map(finite,x))
def offline(record):
    q=record.get('quality') or {};out=record.get('output') or {}
    armors=(record.get('observation') or {}).get('armors')
    point=(record.get('evaluation') or {}).get('estimatedImpactPosition')
    if not q.get('valid') or q.get('inputProfile')!='competition-observation-v1' or out.get('status')!='tracking' or out.get('coordinateFrame')!='rotation-stabilized-camera-origin':return None
    if not vector(out.get('center')) or not vector(out.get('velocity')) or not vector(point):return None
    if not finite(out.get('flightTime')) or out['flightTime']<0 or not finite(out.get('predictionDelaySeconds')) or out['predictionDelaySeconds']<0:return None
    if not isinstance(armors,list) or not armors:return None
    if any(a.get('number') not in (1,3,4,7) or not finite(a.get('width')) or not finite(a.get('height')) or a['width']<=0 or a['height']<=0 for a in armors):return None
    horizon=out['flightTime']+out['predictionDelaySeconds']
    center=[v+out['velocity'][k]*horizon for k,v in enumerate(out['center'])]
    distance=math.hypot(*point);normal=[point[k]-center[k] for k in (0,1)];radius=math.hypot(*normal)
    if distance<=0 or radius<1e-6:return None
    cosine=min(1.,max(0.,abs(normal[0]*point[0]+normal[1]*point[1])/(radius*distance)))
    return [distance,min(a['width'] for a in armors),min(a['height'] for a in armors),horizon,cosine]

def verify_probe(directory):
    max_error=[0.]*5;rows=0
    for line in Path(directory,'geometry-equivalence-cases.jsonl').open(encoding='utf8'):
        item=json.loads(line);values=offline(item['record']);assert values is not None
        for k,(v,expected) in enumerate(zip(values,item['onlineFeatures'])):
            max_error[k]=max(max_error[k],abs(v-expected));assert abs(v-expected)<1e-9
        rows+=1
    result=dict(schema='whuga-python-js-worker-geometry-equivalence-v1',newProjectiles=0,probeFrames=rows,
        maxAbsoluteErrors=max_error,tolerance=1e-9,testDataRead=False)
    Path(directory,'python-geometry-equivalence.json').write_text(json.dumps(result,indent=2)+'\n',encoding='utf8')
    return result

def augmented_rows(paths,features,cal,out):
    verify_probe(out)
    files=[];negative=0;rejected=0
    for source in paths:
        destination=Path(out,'features-'+Path(source).name);files.append(destination)
        with Path(source).open(encoding='utf-8-sig') as stream,destination.open('w',encoding='utf8') as writer:
            for line in stream:
                if not line.strip():continue
                record=json.loads(line);extra=offline(record);q=record.get('quality') or {};base=q.get('features')
                if extra is None or not isinstance(base,list) or len(base)!=8 or not all(map(finite,base)):
                    rejected+=1;continue
                poisoned=dict(record,scene='poison',shooterMotion='poison',distance=999,targetRole=999,
                    physics={'shooterVelocity':[999]*3},position=[999]*3,velocity=[999]*3)
                poisoned['evaluation']={**record['evaluation'],'scorerOnly':{'observer':{'position':[999]*3},'target':{'position':[999]*3}}}
                poisoned['observation']={**record['observation'],'observer':{'position':[999]*3}}
                assert offline(poisoned)==extra;negative+=1
                # Evaluation labels remain in this file only for existing
                # group gates, never in the matrix used by any fitted tree.
                keys=('hit','runId','split','scene','shooterMotion','distance','delayTicks','observationProfile',
                    'targetRole','projectileSpeed','gravity','tracking','inheritMotion','projectileRule')
                data={key:record.get(key) for key in keys}
                data['quality']={**q,'features':base+extra,'featureNames':features}
                writer.write(json.dumps(data,ensure_ascii=False)+'\n')
    Path(out,'extraction-audit.json').write_text(json.dumps(dict(schema='whuga-geometry-extraction-audit-v1',
        newProjectiles=0,testDataRead=False,truthPerturbationChecks=negative,rejectedRows=rejected,
        extraFeatures=EXTRA),indent=2)+'\n',encoding='utf8')
    return cal.read_rows(files)
