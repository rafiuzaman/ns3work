#!/usr/bin/env python3
"""p7_analysis.py -- Paper 7 main analysis (19 Dec 2026). Input: main-results.csv (2,260 runs, one row per run).
Unit of analysis: one configuration (map, vehicles, capacity mix, rho[, deadline]) x one reporting seed (11-20); every
policy is paired on the same unit (same trace, same RngRun, same capacity permutation). Pre-specified tests (design note
A4): mean paired difference with a t-based 95% CI; Wilcoxon signed-rank (zero_method='pratt', two-sided, normal
approximation); Holm correction within each family. Families: F1 = ALAS vs each baseline (pooled core, 5 tests);
F2 = ALAS vs each baseline per core cell (16 x 5 tests); F3 = ablations (4 tests); F4 = ALAS-DQN comparisons (4 tests);
F5 = subsets (ALAS vs nearest and vs best baseline per subset). Writes stats.json and report.txt."""
import json, numpy as np, pandas as pd
from scipy import stats as st

d = pd.read_csv('main-results.csv')
def parse(i):
    t = i.split('-'); s = int(t[-1][1:]); set_ = t[0]
    rec = dict(set=set_, map=t[1], n=int(t[2][1:]), mix=t[3], rho=float(t[4][1:]), seed=s, dl=3.0)
    rest = t[5:-1]
    if set_ == 'D':
        rec['dl'] = float(rest[0][1:]); rest = rest[1:]
    rec['pol'] = '-'.join(rest)
    return rec
P = pd.DataFrame([parse(i) for i in d.id]); d = pd.concat([d.drop(columns=['rho', 'set'], errors='ignore'), P], axis=1)
d['lossUp'] = 100 * d.lostUpload / d.generated; d['lossRes'] = 100 * d.lostResult / d.generated
d['expPct'] = 100 * d.expired / d.generated; d['noSrvPct'] = 100 * d.noServer / d.generated
key = ['set', 'map', 'n', 'mix', 'rho', 'dl', 'seed']
cellk = ['set', 'map', 'n', 'mix', 'rho', 'dl']

def ci(x):
    x = np.asarray(x, float); x = x[~np.isnan(x)]; n = len(x); mu = x.mean()
    h = st.t.ppf(.975, n - 1) * x.std(ddof=1) / np.sqrt(n) if n > 1 else np.nan
    try:
        w = st.wilcoxon(x, zero_method='pratt', alternative='two-sided', method='auto').pvalue if np.any(x != 0) else 1.0
    except ValueError:
        w = 1.0
    return dict(mean=round(mu, 2), lo=round(mu - h, 2), hi=round(mu + h, 2), n=n, p=float(w),
                wins=int((x > 0).sum()), losses=int((x < 0).sum()))
def holm(ps):
    ps = np.asarray(ps); o = np.argsort(ps); m = len(ps); adj = np.empty(m); run = 0
    for r, i in enumerate(o):
        run = max(run, (m - r) * ps[i]); adj[i] = min(1, run)
    return adj
def wide(sub, metric='onTimePct'):
    return sub.pivot_table(index=key, columns='pol', values=metric)

out = {}; R = []
def pr(*a): R.append(' '.join(str(x) for x in a))

# ---------------- core
C = d[d['set'] == 'C']
pols = ['nearest', 'll', 'wm', 'p2c', 'alas', 'dqn', 'oracle']
abl = ['alas-noage', 'alas-noadapt', 'alas-notie', 'alas-norel']
pr('== CORE: mean on-time share (%) per cell (10 seeds)')
tab = C.groupby(['map', 'n', 'mix', 'rho', 'pol']).onTimePct.mean().unstack('pol')[pols + abl].round(1)
pr(tab.to_string()); out['core_means'] = {str(k): v for k, v in tab.to_dict('index').items()}
pr('\nPooled core means:', C.groupby('pol').onTimePct.mean().reindex(pols + abl).round(2).to_dict())
pr('By map:', C.groupby(['map', 'pol']).onTimePct.mean().unstack('pol')[pols].round(2).to_string())
W = wide(C)
fam = {}
for b in ['nearest', 'll', 'wm', 'p2c', 'oracle']:
    fam[f'alas-{b}'] = ci(W['alas'] - W[b])
adj = holm([v['p'] for v in fam.values()])
for (k, v), a in zip(fam.items(), adj): v['p_holm'] = float(a)
out['F1'] = fam
pr('\n== F1 pooled core, ALAS minus baseline (points), n=160:')
for k, v in fam.items(): pr(k, v)
for m in ['grid', 'hyd']:
    Wm = wide(C[C['map'] == m])
    pr(f' {m}:', {b: ci(Wm['alas'] - Wm[b])['mean'] for b in ['nearest', 'll', 'wm', 'p2c', 'oracle', 'dqn']},
       ' ALAS-nearest CI', (ci(Wm['alas'] - Wm['nearest'])['lo'], ci(Wm['alas'] - Wm['nearest'])['hi']))
# F2 per cell
f2 = []
for cell, g in C.groupby(['map', 'n', 'mix', 'rho']):
    Wc = wide(g)
    for b in ['nearest', 'll', 'wm', 'p2c', 'oracle']:
        f2.append((cell, b, ci(Wc['alas'] - Wc[b])))
adj = np.concatenate([holm([x[2]['p'] for x in f2[i:i + 5]]) for i in range(0, len(f2), 5)])  # Holm within each cell (5 tests)
pr('\n== F2 per cell (ALAS - b, mean [CI], wins/10, Holm p within the cell, 5 tests)')
cnt = {}
for (cell, b, v), a in zip(f2, adj):
    v['p_holm'] = float(a)
    sig = 'sig+' if (a < .05 and v['mean'] > 0) else ('sig-' if (a < .05 and v['mean'] < 0) else 'ns')
    cnt.setdefault(b, {}).setdefault(sig, 0); cnt[b][sig] += 1
    if b in ('nearest', 'oracle', 'wm'): pr(cell, b, v['mean'], [v['lo'], v['hi']], f"{v['wins']}/10", round(a, 4), sig)
pr('Per-cell significance counts (16 cells):', cnt); out['F2_counts'] = cnt
out['F2'] = [dict(cell=list(map(str, c)), b=b, **v) for c, b, v in f2]
# F3 ablations
f3 = {a: ci(W['alas'] - W[a]) for a in abl}
adj = holm([v['p'] for v in f3.values()])
for (k, v), a in zip(f3.items(), adj): v['p_holm'] = float(a)
out['F3'] = f3
pr('\n== F3 ablations, ALAS minus variant (points), n=160:')
for k, v in f3.items(): pr(k, v)
for m in ['grid', 'hyd']:
    Wm = wide(C[C['map'] == m]); pr(f' {m}:', {a: ci(Wm['alas'] - Wm[a])['mean'] for a in abl})
for mix in ['eq', 'het']:
    Wm = wide(C[C['mix'] == mix]); pr(f' {mix}:', {a: ci(Wm['alas'] - Wm[a])['mean'] for a in abl})
# F4 DQN
f4 = {'dqn-alas': ci(W['dqn'] - W['alas']), 'dqn-nearest': ci(W['dqn'] - W['nearest']),
      'dqn-wm': ci(W['dqn'] - W['wm']), 'dqn-oracle': ci(W['dqn'] - W['oracle'])}
adj = holm([v['p'] for v in f4.values()])
for (k, v), a in zip(f4.items(), adj): v['p_holm'] = float(a)
out['F4'] = f4
pr('\n== F4 ALAS-DQN (points), n=160:')
for k, v in f4.items(): pr(k, v)
for m in ['grid', 'hyd']:
    Wm = wide(C[C['map'] == m]); pr(f' {m}: dqn-alas', ci(Wm['dqn'] - Wm['alas']), ' dqn-nearest', ci(Wm['dqn'] - Wm['nearest'])['mean'])
pr(' by cell dqn-alas:', {str(c): ci(wide(g)['dqn'] - wide(g)['alas'])['mean'] for c, g in C.groupby(['map', 'n', 'mix', 'rho'])})

# ---------------- mechanism / cost metrics (core means per policy)
mets = ['ctMeanMs', 'ctP95Ms', 'advKBps', 'advPerTask', 'herd', 'jain', 'maxBacklogMs', 'predMaeMs', 'lossUp', 'lossRes',
        'expPct', 'noSrvPct', 'switches']
mm = C.groupby('pol')[mets].mean().reindex(pols + abl).round(3)
pr('\n== Core means of other metrics:'); pr(mm.to_string()); out['core_metrics'] = {k: v for k, v in mm.to_dict('index').items()}
mmh = C[C['rho'] == 0.9].groupby(['map', 'pol'])[['herd', 'jain', 'maxBacklogMs', 'advKBps']].mean().unstack('map').round(3)
pr('\nrho 0.9 by map:'); pr(mmh.reindex(pols + abl).to_string())
for mtr in ['advKBps', 'ctMeanMs', 'herd', 'jain', 'predMaeMs']:
    Wx = wide(C, mtr); out[f'pair_{mtr}'] = {b: ci(Wx['alas'] - Wx[b]) for b in ['nearest', 'll', 'wm', 'p2c'] if b in Wx}
pr('\nALAS - b on advKBps:', {b: v['mean'] for b, v in out['pair_advKBps'].items()})
pr('ALAS - b on ctMeanMs:', {b: v['mean'] for b, v in out['pair_ctMeanMs'].items()})
pr('ALAS - b on herd:', {b: v['mean'] for b, v in out['pair_herd'].items()})
Wp = wide(C, 'predMaeMs'); pr('predMAE alas vs alas-noage (ms):', ci(Wp['alas'] - Wp['alas-noage']), 'll:', Wp['ll'].mean().round(1))

# ---------------- subsets
pr('\n== SUBSETS (ALAS minus b; mean [CI], wins/n)')
f5 = []
for s, g in d[d['set'].isin(['N', 'S', 'R', 'D'])].groupby(['set', 'rho', 'dl']):
    Wg = wide(g); means = g.groupby('pol').onTimePct.mean().round(1).to_dict()
    pr(s, 'means', means)
    for b in ['nearest', 'll', 'wm', 'p2c', 'oracle', 'dqn']:
        if b in Wg:
            v = ci(Wg['alas'] - Wg[b]); f5.append((s, b, v)); pr('   alas-' + b, v['mean'], [v['lo'], v['hi']], f"{v['wins']}/{v['n']}")
adj = np.empty(len(f5)); grp = {}
for i, (s_, b, v) in enumerate(f5): grp.setdefault(s_, []).append(i)
for s_, idx in grp.items(): adj[idx] = holm([f5[i][2]['p'] for i in idx])  # Holm within each subset (6 tests)
for (s, b, v), a in zip(f5, adj): v['p_holm'] = float(a)
out['F5'] = [dict(sub=list(map(str, s)), b=b, **v) for s, b, v in f5]
pr('Subset ALAS-nearest Holm p:', {str(s): round(v['p_holm'], 4) for s, b, v in f5 if b == 'nearest'})
pr('Subset ALAS-wm Holm p:', {str(s): round(v['p_holm'], 4) for s, b, v in f5 if b == 'wm'})
pr('Subset ALAS-dqn Holm p:', {str(s): (v['mean'], round(v['p_holm'], 4)) for s, b, v in f5 if b == 'dqn'})

# ---------------- trade-off sweep W
Wd = d[d['set'] == 'W']
sw = Wd.groupby('pol')[['onTimePct', 'advKBps', 'ctMeanMs', 'herd']].mean().round(2)
pr('\n== W sweep (grid n100 het rho0.9, 10 seeds)'); pr(sw.to_string()); out['W'] = sw.to_dict('index')
ref = C[(C['map'] == 'grid') & (C['n'] == 100) & (C['mix'] == 'het') & (C['rho'] == 0.9)].groupby('pol')[['onTimePct', 'advKBps']].mean().round(2)
pr('Same cell in core:'); pr(ref.to_string())

# ---------------- DQN training
tl = pd.read_csv('train-log.csv')
pr('\n== DQN training: episodes', len(tl), 'wall h', round(tl.wall.sum() / 3600, 1),
   'first10 onTime', round(tl.onTimeShare[:10].mean(), 3), 'last10', round(tl.onTimeShare[-10:].mean(), 3),
   'steps total', int(tl.steps.sum()))
out['train'] = dict(episodes=len(tl), wall_h=round(tl.wall.sum() / 3600, 1), first10=round(tl.onTimeShare[:10].mean(), 3),
                    last10=round(tl.onTimeShare[-10:].mean(), 3), steps=int(tl.steps.sum()))
json.dump(out, open('stats.json', 'w'), indent=1, default=float)
open('report.txt', 'w').write('\n'.join(R) + '\n')
print('\n'.join(R))
