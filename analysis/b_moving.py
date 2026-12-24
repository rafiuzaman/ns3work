"""b_moving.py -- second, independently written analysis of the moving relays (two and three districts, traces 911-920).
Usage: python3 b_moving.py [OUTDIR]   after tools/unpack.sh (needs numpy, pandas, scipy). Writes four tables as CSV files.
On-time share = on-time tasks / generated tasks of a run, in per cent. Unit = trace (n = 10), all differences paired by trace;
95% t interval; exact two-sided Wilcoxon test (all sign patterns, zeros ranked as proposed by Pratt); Holm within a family.
Families: F1 (two districts) and F2 (three districts) = each policy minus the fixed plan with the same number K of UAVs, one
family per K and shift time; F4 = the same when the demand never shifts; F3 = two fixed UAVs minus the best moving policy with one
UAV (the two references oracle and jump are not eligible), one family per number of districts. The timetable with wrong times
(tterr) and the policy cchase were added afterwards and stay outside the families."""
import glob, itertools, os, re, sys
import numpy as np, pandas as pd
from scipy import stats
W = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../work/runs'); OUT = sys.argv[1] if len(sys.argv) > 1 else '.'
os.makedirs(OUT, exist_ok=True); rows = []
for f in glob.glob(W + '/eval*/*.out'):
    L = open(f).read().splitlines()
    pick = lambda k: [l for l in L if l.startswith(k + ',')][0].split(',')[1:]
    d = dict(zip(pick('RESULTHDR'), pick('RESULT'))); u = pick('UAVRES'); d.update(zip(u[0::2], u[1::2]))
    m = re.fullmatch(r'(\d+)-(\dd)\.(p\d+)-(none|k(\d)\.(\w+))', os.path.basename(f)[:-4])
    d.update(trace=int(m[1]), districts=m[2], change=m[3], K=int(m[5] or 0), policy_=m[6] or 'none'); rows.append(d)
D = pd.DataFrame(rows); key = ['districts', 'change', 'K', 'policy_']
for c in 'generated noServer sent arrived expired served resultRx onTime lostUpload lostResult cov val uavKm'.split(): D[c] = pd.to_numeric(D[c])
D['late'] = D.resultRx - D.onTime; fate = ['onTime', 'noServer', 'lostUpload', 'expired', 'lostResult', 'late']
assert (D.groupby(key).trace.nunique() == 10).all() and not D.duplicated(key + ['trace']).any()
assert (D.groupby(['districts', 'change', 'trace']).generated.nunique() == 1).all(), 'task counts differ'
assert (D[fate].sum(axis=1) == D.generated).all(), 'fates do not add up'
D['pct'] = 100 * D.onTime / D.generated; P = D.pivot(index='trace', columns=key, values='pct')
print(len(D), 'runs,', P.shape[1], 'settings, 10 traces each')

def wilcoxon(d):
    d = np.round(d, 10); r = stats.rankdata(abs(d))[d != 0]; s = np.sign(d[d != 0])
    if len(r) == 0: return 1.0
    a = np.array(list(itertools.product((-1, 1), repeat=len(r)))) @ r
    return float((abs(a) >= abs((r * s).sum()) - 1e-9).mean())

def test(a, b, fam, lab):
    d = (P[a] - P[b]).values; n = len(d); h = stats.t.ppf(.975, n - 1) * d.std(ddof=1) / n ** .5
    return dict(family=fam, test=lab, difference=d.mean(), low=d.mean() - h, high=d.mean() + h, above0=int((d > 0).sum()), equal=int((d == 0).sum()), p=wilcoxon(d))

def holm(p):
    p = np.asarray(p); o = np.argsort(p); a = np.empty(len(p)); c = 0
    for i, j in enumerate(o): c = max(c, min(1, (len(p) - i) * p[j])); a[j] = c
    return a

six = ['aura', 'chase', 'swarm', 'tt', 'oracle', 'jump']; fams = []; outside = []
for dd in ('2d', '3d'):
    ch = ['p600', 'p300'] + (['p0'] if dd == '2d' else []); best = []
    for s in ch:
        for K in (1, 2):
            name = f"{'F4' if s == 'p0' else 'F1' if dd == '2d' else 'F2'} {dd} {s} K{K}"
            fams.append([test((dd, s, K, x), (dd, s, K, 'fixed'), name, x + ' - fixed') for x in six if (dd, s, K, x) in P])
            for x, y in (('tterr', 'tt'), ('tterr', 'fixed'), ('cchase', 'chase'), ('cchase', 'fixed'), ('cchase', 'swarm')):
                if (dd, s, K, x) in P: outside.append(test((dd, s, K, x), (dd, s, K, y), f'{dd} {s} K{K}', f'{x} - {y}'))
            outside.append(test((dd, s, K, 'fixed'), (dd, s, 0, 'none'), f'{dd} {s} K{K}', 'fixed - none'))
        b = max([x for x in six[:4] if (dd, s, 1, x) in P], key=lambda x: P[(dd, s, 1, x)].mean())
        best.append(test((dd, s, 2, 'fixed'), (dd, s, 1, b), f'F3 {dd}', f'{s} fixed K2 - {b} K1'))
    fams.append(best)
F = pd.concat([pd.DataFrame(f).assign(holm=lambda t: holm(t.p)) for f in fams], ignore_index=True); E = pd.DataFrame(outside)
M = D.groupby(key)[['pct', 'cov', 'val', 'uavKm']].mean(); S = D[key].join(D[fate].mul(100 / D.generated, axis=0)).groupby(key).mean()
for n, t, i in (('means', M, True), ('families', F, False), ('outside', E, False), ('fates', S, True)):
    t.round(4).to_csv(f'{OUT}/moving-{n}.csv', index=i); print('\n' + n + '\n' + t.round(4).to_string(index=i))
