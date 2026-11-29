"""Independent deterministic 8-feature candidate; reads train/validation only.

No test file, scene identity or engine state is used as a model feature.
Validation groups are evaluation/selection labels only. Export is unvalidated.
"""
import hashlib
import importlib.util
import json
from pathlib import Path
import numpy as np

ROOT=Path(r'C:\Users\CH\Documents\ChatGPT\robomaster自定义客户端开发\whuga-milestone2-20261129')
OUT=ROOT/'geometry-candidate'
TRAIN=ROOT/'calibration-inherited/train.jsonl'
VALIDATION=ROOT/'calibration-inherited/validation.jsonl'
CALIBRATOR=Path(r'C:\Users\CH\Desktop\robot记录\luojiafox\whugamaster\autoaim_bridge\tests\calibrate-hit-rate.py')
FEATURES=['uncertaintyNorm','aimYawNorm','aimPitchNorm','observationAge','innovationNorm','switchRecency','speedFlightNorm','turnRateAbs']
spec=importlib.util.spec_from_file_location('existing_calibration',CALIBRATOR)
cal=importlib.util.module_from_spec(spec);spec.loader.exec_module(cal)
OUT.mkdir(parents=True,exist_ok=True)
from geometry_features import EXTRA,augmented_rows
FEATURES=FEATURES+EXTRA
names,rows,dropped=augmented_rows([TRAIN,VALIDATION],FEATURES,cal,OUT)
assert names==FEATURES
assert all(row['split'] in ('train','validation') for row in rows)
parts={split:[r for r in rows if r['split']==split] for split in ('train','validation')}
assert not ({r['group'] for r in parts['train']}&{r['group'] for r in parts['validation']})
x={s:np.asarray([r['values'] for r in part],dtype=float) for s,part in parts.items()}
y={s:np.asarray([r['hit'] for r in part],dtype=float) for s,part in parts.items()}
bounds=np.column_stack((x['train'].min(axis=0),x['train'].max(axis=0)))
in_bounds={s:np.all((v>=bounds[:,0])&(v<=bounds[:,1]),axis=1) for s,v in x.items()}

def evaluate(probability):
    # Exactly the existing numerical gates, applied provisionally on validation.
    # These results select a candidate; they are not a held-out acceptance.
    raw=cal.metrics(y['validation'],probability)
    support_bins=[[b['lower'],round(b['lower']+.1,1)] for b in raw['bins'] if b['count']>=100]
    support=np.zeros(len(probability),dtype=bool)
    for lo,hi in support_bins:support|=(probability>=lo)&(probability<=hi)
    support&=in_bounds['validation']
    grouped=cal.grouped_metrics(parts['validation'],y['validation'],probability,support)
    score=cal.metrics(y['validation'][support],probability[support])
    violations=[]
    if support.mean()<.8 or support.sum()<200:violations.append('coverage')
    if score['ece']>.05:violations.append('ece_above_0.05')
    if score['brier']>np.mean((y['validation'][support]-y['train'].mean())**2)+1e-6:violations.append('brier_worse_prior')
    for b in score['bins']:
        if b['count']>=100 and abs(b['predicted']-b['actual'])>.10:violations.append('probability_bin_'+str(b['lower']))
    bad_groups=[]
    for kind,entries in grouped.items():
        for g in entries:
            n=g['supportedCount'];p=g.get('meanPredicted');ci=g.get('observedWilson95')
            bad=(n>=100 and g['absoluteMeanError']>.10) or (n>=30 and (p<ci[0]-.05 or p>ci[1]+.05))
            if bad:bad_groups.append(dict(groupType=kind,**g))
    violations.extend('condition:'+str(g['condition']) for g in bad_groups)
    return dict(fullValidation=raw,supportedValidation=score,coverage=float(support.mean()),
        supportedCount=int(support.sum()),supportedProbabilityBins=support_bins,
        violations=violations,badGroups=bad_groups,allGroupMetrics=grouped)

mean=x['train'].mean(axis=0);scale=np.maximum(x['train'].std(axis=0),1e-6)
baseline=[]
for penalty in (.01,.1,1.,10.):
    w=cal.fit((x['train']-mean)/scale,y['train'],penalty)
    p=cal.sigmoid(w[0]+((x['validation']-mean)/scale)@w[1:])
    baseline.append((float(np.mean((p-y['validation'])**2)),penalty,p,w))
_,penalty,baseline_p,baseline_w=min(baseline,key=lambda t:(t[0],-t[1]))
baseline_report=evaluate(baseline_p)
baseline_report['penalty']=penalty

# Fixed quantile binning is learned only from training inputs. Histograms make
# the bounded-depth Newton logistic boosting deterministic and dependency-free.
edges=[np.unique(np.quantile(x['train'][:,j],np.linspace(0,1,33)[1:-1])) for j in range(len(FEATURES))]
bins=np.column_stack([np.searchsorted(edges[j],x['train'][:,j],side='left') for j in range(len(FEATURES))])
def fit_tree(gradient,hessian,max_depth,min_leaf,l2):
    nodes=[]
    def build(indices,depth):
        number=len(nodes);nodes.append(None)
        g=float(gradient[indices].sum());h=float(hessian[indices].sum())
        leaf=[-1,float(np.clip(g/(h+l2),-2.,2.)),0,0]
        best=None;best_gain=1e-9
        if depth<max_depth and len(indices)>=2*min_leaf:
            for j in range(len(FEATURES)):
                count=np.bincount(bins[indices,j],minlength=len(edges[j])+1)
                cg=np.cumsum(np.bincount(bins[indices,j],weights=gradient[indices],minlength=len(count)))[:-1]
                ch=np.cumsum(np.bincount(bins[indices,j],weights=hessian[indices],minlength=len(count)))[:-1]
                cn=np.cumsum(count)[:-1]
                gain=cg*cg/(ch+l2)+(g-cg)**2/(h-ch+l2)-g*g/(h+l2)
                gain[(cn<min_leaf)|(len(indices)-cn<min_leaf)]=-np.inf
                if len(gain):
                    k=int(np.argmax(gain))
                    if gain[k]>best_gain:best_gain=float(gain[k]);best=(j,k)
        if best is None:nodes[number]=leaf
        else:
            j,k=best;left_mask=bins[indices,j]<=k
            left=build(indices[left_mask],depth+1);right=build(indices[~left_mask],depth+1)
            nodes[number]=[j,float(edges[j][k]),left,right]
        return number
    build(np.arange(len(gradient)),0)
    return nodes

def tree_predict(nodes,data):
    prediction=np.empty(len(data))
    def visit(node,indices):
        feature,threshold,left,right=nodes[node]
        if feature<0:prediction[indices]=threshold
        else:
            mask=data[indices,feature]<=threshold
            visit(left,indices[mask]);visit(right,indices[~mask])
    visit(0,np.arange(len(data)))
    return prediction

intercept=float(np.log(np.clip(y['train'].mean(),.001,.999)/(1-np.clip(y['train'].mean(),.001,.999))))
grid=[];models={};learning_rate=.1
for depth in (2,3,4):
    for min_leaf in (40,80):
        trainscore=np.full(len(x['train']),intercept);valscore=np.full(len(x['validation']),intercept);trees=[]
        for iteration in range(1,161):
            p=cal.sigmoid(trainscore)
            tree=fit_tree(y['train']-p,np.maximum(p*(1-p),1e-6),depth,min_leaf,10.)
            trees.append(tree);trainscore+=learning_rate*tree_predict(tree,x['train']);valscore+=learning_rate*tree_predict(tree,x['validation'])
            if iteration not in (30,60,100,160):continue
            for temperature in (1.,1.25,1.5):
                identity=f'd{depth}-leaf{min_leaf}-trees{iteration}-temperature{temperature}'
                probability=cal.sigmoid(valscore/temperature);evaluation=evaluate(probability)
                model=dict(modelType='histogram-logistic-gbdt',intercept=intercept,learningRate=learning_rate,
                    scoreTemperature=temperature,trees=trees.copy())
                size=len(json.dumps(model,separators=(',',':')).encode())
                summary=dict(id=identity,maxDepth=depth,minLeaf=min_leaf,trees=iteration,temperature=temperature,
                    nodeCount=sum(len(t) for t in trees),compactModelBytes=size,
                    fullBrier=evaluation['fullValidation']['brier'],supportedBrier=evaluation['supportedValidation']['brier'],
                    ece=evaluation['supportedValidation']['ece'],coverage=evaluation['coverage'],
                    violationCount=len(evaluation['violations']),violations=evaluation['violations'])
                grid.append(summary)
                # Stay below the existing Host's 64KiB line admission budget.
                if size<=45000:models[identity]=(model,evaluation,probability.copy())
        print(json.dumps(dict(finishedDepth=depth,minLeaf=min_leaf)),flush=True)

eligible=[g for g in grid if g['id'] in models]
selected=min(eligible,key=lambda g:(g['violationCount'],g['fullBrier'],g['nodeCount']))
model,evaluation,probability=models[selected['id']]
selected_train_score=np.full(len(x['train']),model['intercept'])
for tree in model['trees']:selected_train_score+=model['learningRate']*tree_predict(tree,x['train'])
selected_train_metrics=cal.metrics(y['train'],cal.sigmoid(selected_train_score/model['scoreTemperature']))
fields=('domain','speed','gravity','trackingMode','workerBuild','motionGate','inputProfile','projectileRule')
conditions={}
for field in fields:
    values={r[field] for r in rows};assert len(values)==1,(field,values);conditions[field]=next(iter(values))
conditions['targetNumbers']=sorted({r['targetNumber'] for r in parts['train']})
profile=dict(schema='whuga-hit-calibration-v2',profileId='whuga-original-input-inherited-geometry-tree-candidate-20261129',
    featureNames=FEATURES,validated=False,conditions=conditions,bounds=bounds.tolist(),
    probabilityMeaning="one currently emitted virtual projectile hits the current target's damageable armor",
    sampleCount=len(rows),runCount=len({r['group'] for r in rows}),
    inputFiles=[str(TRAIN),str(VALIDATION)],testDataRead=False,
    inputSha256={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in (TRAIN,VALIDATION)},
    supportedProbabilityBins=evaluation['supportedProbabilityBins'],**model)
baseline_brier=baseline_report['fullValidation']['brier']
strong_signal=(selected['fullBrier']<=baseline_brier-.005 and not evaluation['violations'])
nearby_improved=[g['id'] for g in eligible if g['fullBrier']<baseline_brier-.005 and not g['violations']]
report=dict(schema='whuga-thirteen-feature-tree-validation-research-v1',testDataRead=False,
    allowedFeatures=FEATURES,groupLabelsUsedAsFeatures=False,
    counts={s:len(v) for s,v in parts.items()},droppedRows=dropped,
    disjointRuns=True,boundary='Validation selected candidate; not independent heldout evidence or accepted deployment.',
    baseline=baseline_report,selected=selected,selectedTrainMetrics=selected_train_metrics,selectedEvaluation=evaluation,
    validationStrongSignal=strong_signal,nearbyPassingImprovedCandidates=nearby_improved,
    candidates=grid)
OUT.joinpath('tree-candidate-v2.json').write_text(json.dumps(profile,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
OUT.joinpath('tree-validation-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
OUT.joinpath('validation-predictions.jsonl').write_text(''.join(json.dumps(dict(runId=r['group'],hit=r['hit'],
    baselineProbability=float(b),candidateProbability=float(p)),ensure_ascii=False)+'\n' for r,b,p in zip(parts['validation'],baseline_p,probability)),encoding='utf-8')
print(json.dumps(dict(selected=selected,baselineBrier=baseline_brier,validationStrongSignal=strong_signal,
    nearbyPassingImprovedCandidates=len(nearby_improved),exportBytes=len(json.dumps(profile,separators=(',',':')).encode())),ensure_ascii=False),flush=True)
