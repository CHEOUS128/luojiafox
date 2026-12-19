"""Export retrospective estimates without changing recorded online values.

Scenario names, engine states and hit labels are copied for evaluation only;
they are never used to calculate an estimate. Rejected models produce only an
explicit experimental candidate column and no supported posthoc probability.
"""
import argparse
import bisect
import csv
import hashlib
import json
import math
from pathlib import Path

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('shots',nargs='+');p.add_argument('--model',required=True);p.add_argument('--output',required=True);p.add_argument('--report',required=True)
a=p.parse_args();model_path=Path(a.model);model=json.loads(model_path.read_text(encoding='utf-8-sig'))
model_hash=hashlib.sha256(model_path.read_bytes()).hexdigest();names=model.get('featureNames',[])
def evaluate(q,public_rule):
    values=q.get('features')
    if not q.get('valid') or not isinstance(values,list) or q.get('featureNames')!=names or len(values)!=len(names):return None,None,'invalid_quality'
    if not all(isinstance(x,(int,float)) and math.isfinite(x) for x in values):return None,None,'nonfinite_features'
    conditions=model.get('conditions') or {}
    profile={'domain':q.get('domain'),'speed':q.get('projectileSpeed'),'gravity':q.get('gravity'),
             **{k:q.get(k) for k in ['trackingMode','workerBuild','motionGate','inputProfile']},'projectileRule':public_rule}
    if any(k!='targetNumbers' and profile.get(k)!=v for k,v in conditions.items()) or q.get('targetNumber') not in conditions.get('targetNumbers',[]):return None,None,'outside_profile'
    try:
        z=model['intercept']+sum(w*(x-m)/s for x,w,m,s in zip(values,model['coefficients'],model['mean'],model['scale']))
        probability=1/(1+math.exp(-max(-40,min(40,z))))
        points=model.get('calibrationPoints')
        if points:
            xs=[point[0] for point in points];index=bisect.bisect_left(xs,probability)
            if index==0:probability=points[0][1]
            elif index==len(points):probability=points[-1][1]
            else:
                left,right=points[index-1],points[index]
                probability=left[1]+(right[1]-left[1])*(probability-left[0])/(right[0]-left[0])
        if any(x<bound[0] or x>bound[1] for x,bound in zip(values,model['bounds'])):return probability,None,'outside_feature_bounds'
        if 'supportedProbabilityBins' in model and not any(lo<=probability<=hi for lo,hi in model['supportedProbabilityBins']):return probability,None,'insufficient_probability_support'
        if model.get('validated') is not True:return probability,None,'model_not_validated'
        return probability,probability,'supported_posthoc'
    except (KeyError,TypeError,ValueError,ZeroDivisionError,OverflowError):return None,None,'invalid_model'
rows=[];counts={};candidate_count=0;feature_count=0;valid_count=0;recorded_count=0
for file in a.shots:
    for line in Path(file).read_text(encoding='utf-8-sig').splitlines():
        if not line.strip():continue
        original=json.loads(line);q=original.get('quality') or {};public_rule=original.get('projectileRule') or ('muzzle-relative-with-motion' if original.get('inheritMotion') else 'world-fixed-no-motion')
        candidate,probability,reason=evaluate(q,public_rule);counts[reason]=counts.get(reason,0)+1
        candidate_count+=candidate is not None;feature_count+=bool(q.get('valid'));valid_count+=probability is not None
        recorded=q.get('probability');recorded_count+=recorded is not None
        rows.append(dict(split=original.get('split'),runId=original.get('runId'),seed=original.get('seed'),shotId=original.get('shotId'),shotTime=original.get('shotTime'),
                         scene=original.get('scene'),shooterMotion=original.get('shooterMotion'),distance=original.get('distance'),targetRole=original.get('targetRole'),delayTicks=original.get('delayTicks'),
                         hit=int(original['hit']),reason=original.get('reason'),projectileRule=public_rule,
                         recordedProbability=recorded,recordedCalibrated=q.get('calibrated'),
                         posthocProbability=probability,posthocCandidateProbability=candidate,posthocSupported=probability is not None,posthocReason=reason,
                         posthocModelValidated=model.get('validated') is True,posthocProfileId=model.get('profileId'),posthocModelSha256=model_hash))
destination=Path(a.output);destination.parent.mkdir(parents=True,exist_ok=True)
with destination.open('w',encoding='utf-8',newline='') as stream:
    writer=csv.DictWriter(stream,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
report=dict(schema='whuga-posthoc-probability-export-v1',rows=len(rows),featureValidRows=feature_count,numericCandidateRows=candidate_count,
            supportedPosthocRows=valid_count,unsupportedPosthocRows=len(rows)-valid_count,originalRecordedProbabilityRows=recorded_count,
            modelValidated=model.get('validated') is True,profileId=model.get('profileId'),modelSha256=model_hash,reasons=counts,
            meaning='Retrospective estimate from the fitted model, not the probability displayed during collection. recordedProbability is copied unchanged. Empty probability cells represent null/unknown. Rejected models have no supported posthocProbability; candidate values are explicitly experimental.',
            inputs=[dict(file=str(Path(file).resolve()),sha256=hashlib.sha256(Path(file).read_bytes()).hexdigest()) for file in a.shots])
Path(a.report).write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps({k:report[k] for k in ['rows','featureValidRows','numericCandidateRows','supportedPosthocRows','originalRecordedProbabilityRows','modelValidated']}))
