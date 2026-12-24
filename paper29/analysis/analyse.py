"""Rebuild the summaries and the paired tests from the per-run results, and compare them with the stored files.
Unit of analysis: one network layout (30 per setting). Runs in which 95% of the devices are not back within 24 h
count as 24 h. Mean and 95% t interval; Wilcoxon signed-rank test with zero differences kept (Pratt, normal
approximation); Holm correction within each block of the main study and over the 24 tests of the extra block."""
import os, sys, numpy as np, pandas as pd
from scipy import stats
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'results')
ci = lambda x: stats.t.ppf(.975, len(x)-1) * np.std(x, ddof=1) / len(x)**.5
def wil(d):
    d = np.round(d, 9)   # equal differences must count as ties
    return 1.0 if not np.any(d) else stats.wilcoxon(d, zero_method='pratt', method='approx').pvalue
def holm(p):
    p = np.asarray(p, float); o = np.argsort(p); q = np.empty(len(p)); m = 0
    for i, k in enumerate(o): m = max(m, min(1, p[k]*(len(p)-i))); q[k] = m
    return q
def close(name, a, b, tol): print(f'{name}: {len(a)} values, largest difference {np.nanmax(np.abs(np.asarray(a, float)-np.asarray(b, float))):.2g}', 'OK' if np.nanmax(np.abs(np.asarray(a, float)-np.asarray(b, float))) <= tol else 'DIFFERS')
r = pd.read_csv(f'{D}/main/main_runs.csv.gz'); r['h'] = np.where(r.t95 < 0, 24, r.t95/60); r['off'] = 100*(1-r.h12)
g = r.groupby(['block', 'name']); s = pd.read_csv(f'{D}/main/main_summary.csv').set_index(['block', 'setting'])
m = g.agg(n=('seed', 'size'), off=('off', 'mean'), reached=('t95', lambda x: (x >= 0).sum())).reindex(s.index)
print('main study:', len(r), 'runs,', len(m), 'settings,', set(m.n), 'layouts each')
close('share offline after 12 h', m.off, s.offline12_pct, .06); close('layouts back within 24 h', m.reached, s.reached95, 0)
V = {k: x.sort_values('seed') for k, x in g}; t = pd.read_csv(f'{D}/main/main_paired_tests.csv'); A = []
for _, x in t.iterrows():
    d = V[x.block, x.setting].h.values - V[x.block, x.reference].h.values; A.append((d.mean(), ci(d), wil(d)))
A = np.array(A); close('paired difference (h)', A[:, 0], t['diff_h'], 1e-6); close('interval (h)', A[:, 1], t.ci, 1e-6); close('p', A[:, 2], t.p, 1e-6)
q = np.empty(len(t))
for b, i in t.groupby('block').indices.items(): q[i] = holm(A[i, 2])
close('p after Holm', q, t.p_holm, 1e-6)
e = pd.read_csv(f'{D}/extra/extra_runs.csv.gz'); print('extra block:', len(e), 'runs')
W = {k: x.sort_values('seed').off12.values for k, x in e.groupby('name')}; u = pd.read_csv(f'{D}/extra/extra_paired_tests.csv'); B = []
for _, x in u.iterrows():
    a = x['case']; pick = {'start': f'{a}|30|1', 'timer': f'{a}|0|60', 'both': f'{a}|30|60'}
    i, j = [y.strip().split('_')[0] for y in x.cmp.split(' - ')]; d = W[pick[i]] - W[pick[j]]; B.append((d.mean(), wil(d)))
B = np.array(B); close('paired difference (points)', B[:, 0], u['diff'], .006); close('p', B[:, 1], u.p, 1e-6); close('p after Holm', holm(B[:, 1]), u.p_holm, 1e-6)
