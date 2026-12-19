"""Fit a game-profile hit estimate from real emitted-shot outcomes.

Only online quality features enter the fit. Entire runs, never neighbouring
frames, are separated. The output remains unvalidated unless held-out evidence
passes; consumers must then keep probability null. No recognition network/GPU.
"""
import argparse
import hashlib
import json
from pathlib import Path
import numpy as np


def sigmoid(z):
    return 1.0 / (1.0 + np.exp(-np.clip(z, -40, 40)))


def fit(x, y, penalty):
    # The intercept is unpenalised. Damped Newton iterations, with a line search,
    # handle imbalanced outcomes without treating perfect training as evidence.
    a = np.column_stack((np.ones(len(x)), x))
    weights = np.zeros(a.shape[1])
    prior = np.clip(y.mean(), .001, .999)
    weights[0] = np.log(prior / (1 - prior))
    regularizer = np.diag([0.0] + [penalty] * x.shape[1])

    def loss(w):
        z = a @ w
        return float(np.sum(np.logaddexp(0, z) - y * z) + .5 * w @ regularizer @ w)

    for _ in range(150):
        p = sigmoid(a @ weights)
        gradient = a.T @ (p - y) + regularizer @ weights
        hessian = (a.T * np.maximum(p * (1 - p), 1e-8)) @ a + regularizer
        delta = np.linalg.solve(hessian + np.eye(len(weights)) * 1e-8, gradient)
        old = loss(weights)
        step = 1.0
        while step > 1e-7 and loss(weights - step * delta) > old:
            step *= .5
        weights -= step * delta
        if np.linalg.norm(step * delta) < 1e-7:
            break
    return weights


def metrics(labels, probability):
    bins = []
    identifiers=np.minimum(9,np.maximum(0,(probability*10).astype(int)))
    for index in range(10):
        lower=index/10
        mask=identifiers==index
        if mask.any():
            bins.append(dict(lower=round(float(lower), 1), count=int(mask.sum()),
                             predicted=float(probability[mask].mean()), actual=float(labels[mask].mean())))
    ece = sum(b['count'] * abs(b['predicted'] - b['actual']) for b in bins) / len(labels)
    return dict(count=len(labels), hits=int(labels.sum()), observedRate=float(labels.mean()),
                brier=float(np.mean((labels - probability) ** 2)), ece=ece, bins=bins)


def grouped_metrics(rows, labels, probability, supported):
    # Scenario identities are evaluation labels only. They never enter model
    # features or the online worker, and unknown coverage remains visible.
    dimensions = {
        'motion': lambda r: (r['shooterMotion'], r['scene']),
        'motion_distance_delay_role': lambda r: (r['shooterMotion'], r['scene'], r['distance'], r['delayTicks'], r['targetNumber']),
    }
    result = {}
    for name, key in dimensions.items():
        groups = {}
        for i, row in enumerate(rows):
            groups.setdefault(key(row), []).append(i)
        entries = []
        for group, indices in sorted(groups.items(), key=lambda x: str(x[0])):
            indices = np.array(indices)
            mask = indices[supported[indices]]
            entry = dict(condition=list(group), totalCount=len(indices), supportedCount=len(mask),
                         coverage=float(len(mask)/len(indices)))
            if len(mask):
                entry.update(metrics(labels[mask], probability[mask]))
                n = len(mask); p = float(labels[mask].mean()); z = 1.959963984540054
                denominator = 1+z*z/n
                centre = (p+z*z/(2*n))/denominator
                half = z*np.sqrt(p*(1-p)/n+z*z/(4*n*n))/denominator
                entry['observedWilson95'] = [max(0., float(centre-half)), min(1., float(centre+half))]
                entry['meanPredicted'] = float(probability[mask].mean())
                entry['absoluteMeanError'] = abs(entry['meanPredicted']-p)
            entries.append(entry)
        result[name] = entries
    return result


def isotonic_points(probability, labels):
    # Fixed before the fresh test: 100-observation pre-bins, then pool adjacent
    # decreasing rates. Jeffreys half-counts prevent unjustified exact 0 or 1.
    order = np.argsort(probability, kind='stable')
    chunks = [order[i:i+100] for i in range(0, len(order), 100)]
    if len(chunks)>1 and len(chunks[-1])<50:
        chunks[-2]=np.concatenate((chunks[-2],chunks[-1]));chunks.pop()
    blocks=[]
    for indices in chunks:
        weight=len(indices)+1.0
        blocks.append([weight,float(labels[indices].sum())+.5,float(probability[indices].mean())*weight])
        while len(blocks)>1 and (blocks[-2][1]/blocks[-2][0]>blocks[-1][1]/blocks[-1][0] or
                                blocks[-2][2]/blocks[-2][0]>=blocks[-1][2]/blocks[-1][0]):
            right=blocks.pop();left=blocks.pop();blocks.append([left[i]+right[i] for i in range(3)])
    points=[[b[2]/b[0],b[1]/b[0]] for b in blocks]
    if points[0][0]>0:points.insert(0,[0.0,points[0][1]])
    if points[-1][0]<1:points.append([1.0,points[-1][1]])
    return points


def read_rows(paths):
    rows = []
    names = None
    dropped = 0
    for path in paths:
        for line in Path(path).read_text(encoding='utf-8-sig').splitlines():
            if not line.strip():
                continue
            record = json.loads(line)
            q = record.get('quality') or {}
            values = q.get('features', record.get('features'))
            row_names = q.get('featureNames', record.get('featureNames'))
            outcome = record.get('hit')
            group = record.get('runId', record.get('run'))
            if not isinstance(values, list) or outcome not in (0, 1, False, True) or group is None:
                dropped += 1
                continue
            if not row_names or len(row_names) != len(values) or not np.isfinite(values).all():
                dropped += 1
                continue
            if names is None:
                names = row_names
            if names != row_names:
                raise ValueError('Mixed quality feature schemas; calibrate each profile separately')
            split = record.get('split')
            if split not in ('train', 'validation', 'test'):
                bucket = int(hashlib.sha256(str(group).encode()).hexdigest()[:8], 16) % 10
                split = 'train' if bucket < 6 else 'validation' if bucket < 8 else 'test'
            rows.append(dict(values=values, hit=int(outcome), group=str(group), split=split,
                             scene=record.get('scene'), profile=record.get('profileId', q.get('profileId')),
                             shooterMotion=record.get('shooterMotion', 'stationary'),
                             distance=record.get('distance'), delayTicks=record.get('delayTicks'),
                             domain=record.get('observationProfile', q.get('domain')),
                             targetNumber=record.get('targetRole', q.get('targetNumber')),
                             speed=record.get('projectileSpeed', q.get('projectileSpeed')),
                             gravity=record.get('gravity', q.get('gravity')),
                             trackingMode=q.get('trackingMode', record.get('tracking')),
                             workerBuild=q.get('workerBuild', (record.get('output') or {}).get('build')),
                             motionGate=q.get('motionGate'),inputProfile=q.get('inputProfile'),
                             projectileRule=record.get('projectileRule', 'muzzle-relative-with-motion' if record.get('inheritMotion') else 'world-fixed-no-motion')))
    return names, rows, dropped


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('shots', nargs='+')
    parser.add_argument('--output', required=True)
    parser.add_argument('--report', required=True)
    parser.add_argument('--profile-id', required=True)
    parser.add_argument('--monotone-calibration', action='store_true',
                        help='Fit a fixed PAV calibration on validation runs, then evaluate fresh test runs')
    args = parser.parse_args()
    names, rows, dropped = read_rows(args.shots)
    groups = {}
    for row in rows:
        if row['group'] in groups and groups[row['group']] != row['split']:
            raise ValueError('A complete run appears in multiple splits')
        groups[row['group']] = row['split']
    parts = {name: [r for r in rows if r['split'] == name] for name in ('train', 'validation', 'test')}
    reasons = []
    if not names or any(len(parts[s]) < n for s, n in [('train', 500), ('validation', 200), ('test', 200)]):
        reasons.append('insufficient_disjoint_run_samples')
    if any(len({r['hit'] for r in parts[s]}) < 2 for s in parts):
        reasons.append('both_hit_and_miss_outcomes_required_in_every_split')
    domains={r['domain'] for r in rows};speeds={r['speed'] for r in rows};gravities={r['gravity'] for r in rows}
    if any(r['projectileRule'] not in ('world-fixed-no-motion','muzzle-relative-with-motion') for r in rows):
        reasons.append('invalid_public_projectile_rule')
    targets={r['targetNumber'] for r in parts['train']}
    if not rows or len(domains)!=1 or None in domains or len(speeds)!=1 or None in speeds or len(gravities)!=1 or None in gravities or None in targets:
        reasons.append('missing_or_mixed_profile_conditions')
    profile = dict(schema='whuga-hit-calibration-v1', profileId=args.profile_id,
                   featureNames=names or [], validated=False, probabilityMeaning="next emitted virtual projectile hits the current target's damageable armor",
                   sampleCount=len(rows), runCount=len(groups), inputFiles=[str(Path(p).resolve()) for p in args.shots])
    if 'missing_or_mixed_profile_conditions' not in reasons:
        profile['conditions']=dict(domain=next(iter(domains)),targetNumbers=sorted(targets),
                                   speed=next(iter(speeds)),gravity=next(iter(gravities)))
        for key in ('trackingMode','workerBuild','motionGate','inputProfile','projectileRule'):
            values={r[key] for r in rows}
            if len(values)==1 and None not in values:
                profile['conditions'][key]=next(iter(values))
            elif len(values)>1:
                reasons.append('mixed_algorithm_condition_'+key)
    report = dict(profileId=args.profile_id, droppedRows=dropped, counts={s: len(r) for s, r in parts.items()},
                  disjointRuns=True, accepted=False, reasons=reasons)
    if not reasons:
        x = {s: np.array([r['values'] for r in parts[s]], dtype=float) for s in parts}
        y = {s: np.array([r['hit'] for r in parts[s]], dtype=float) for s in parts}
        mean, scale = x['train'].mean(axis=0), x['train'].std(axis=0)
        scale = np.maximum(scale, 1e-6)
        normalized = {s: (v - mean) / scale for s, v in x.items()}
        candidates = []
        for penalty in (.01, .1, 1.0, 10.0):
            w = fit(normalized['train'], y['train'], penalty)
            p = sigmoid(w[0] + normalized['validation'] @ w[1:])
            candidates.append((metrics(y['validation'], p)['brier'], penalty, w))
        _, penalty, weights = min(candidates, key=lambda c: (c[0], -c[1]))
        raw = {s: sigmoid(weights[0] + normalized[s] @ weights[1:]) for s in parts}
        points=isotonic_points(raw['validation'],y['validation']) if args.monotone_calibration else None
        probability={s:np.interp(p,np.array(points)[:,0],np.array(points)[:,1]) if points else p for s,p in raw.items()}
        results = {s: metrics(y[s], probability[s]) for s in parts}
        support_bins=[[b['lower'],round(b['lower']+.1,1)] for b in results['validation']['bins'] if b['count']>=100]
        bounds_array = np.column_stack((x['train'].min(axis=0), x['train'].max(axis=0)))
        supported = np.all((x['test'] >= bounds_array[:, 0]) & (x['test'] <= bounds_array[:, 1]), axis=1)
        probability_supported=np.zeros(len(x['test']),dtype=bool)
        for lower,upper in support_bins:
            probability_supported|=(probability['test']>=lower)&(probability['test']<=upper)
        supported&=probability_supported
        coverage = float(supported.mean())
        if coverage < .8 or int(supported.sum()) < 200:
            reasons.append('insufficient_heldout_profile_coverage')
        all_predictions = probability['test']
        heldout = metrics(y['test'][supported], all_predictions[supported]) if supported.any() else results['test']
        per_group = grouped_metrics(parts['test'],y['test'],all_predictions,supported)
        constant_brier = float(np.mean((y['test'][supported] - y['train'].mean()) ** 2)) if supported.any() else 0
        if heldout['ece'] > .05:
            reasons.append('heldout_expected_calibration_error_above_0.05')
        if heldout['brier'] > constant_brier + 1e-6:
            reasons.append('heldout_brier_worse_than_training_prior')
        # A small global ECE must not hide an obviously overconfident supported bin.
        if any(b['count'] >= 100 and abs(b['predicted'] - b['actual']) > .10 for b in heldout['bins']):
            reasons.append('supported_probability_bin_error_above_0.10')
        if any(g['supportedCount'] >= 100 and g.get('absoluteMeanError',0) > .10
               for entries in per_group.values() for g in entries):
            reasons.append('supported_motion_condition_error_above_0.10')
        # A 56-shot zero-hit condition must not disappear merely because it is
        # smaller than the old 100-shot gate. Account for sampling uncertainty
        # explicitly, while reporting even smaller conditions as limited data.
        if any(g['supportedCount'] >= 30 and
               (g['meanPredicted'] < g['observedWilson95'][0]-.05 or
                g['meanPredicted'] > g['observedWilson95'][1]+.05)
               for entries in per_group.values() for g in entries):
            reasons.append('supported_condition_confidence_interval_mismatch')
        bounds = bounds_array.tolist()
        profile.update(mean=mean.tolist(), scale=scale.tolist(), coefficients=weights[1:].tolist(),
                       intercept=float(weights[0]), bounds=bounds, penalty=penalty,
                       validated=not reasons, validation=heldout, heldoutCoverage=coverage)
        profile['supportedProbabilityBins']=support_bins
        if points:profile['calibrationPoints']=points
        report.update(results=results, constantPriorBrier=constant_brier, selectedPenalty=penalty,
                      heldoutCoverage=coverage, supportedHeldout=heldout, heldoutGroups=per_group,
                      accepted=not reasons, reasons=reasons)
    for path, value in [(args.output, profile), (args.report, report)]:
        destination = Path(path)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('accepted', 'counts', 'reasons')}, ensure_ascii=False))


if __name__ == '__main__':
    main()
