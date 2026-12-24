"""b_fixed.py RUNS.tgz -- second, independently written analysis of the fixed relays (runs/main1.tgz, 560 runs).
Unit = trace (mean of the 2 draws); paired t interval, exact Wilcoxon-Pratt, Holm within a family."""
import os, sys, tarfile
import numpy as np, pandas as pd
from scipy import stats

t = tarfile.open(sys.argv[1])
rows = []
for m in t.getmembers():
    if not m.name.endswith('.out'):
        continue
    L = t.extractfile(m).read().decode().splitlines()
    h = [l for l in L if l.startswith('RESULTHDR,')][0].split(',')[1:]
    r = [l for l in L if l.startswith('RESULT,')][0].split(',')[1:]
    d = dict(zip(h, r))
    a = os.path.basename(m.name)[:-4].split('-')          # subset-setting-sTRACE-dDRAW
    d.update(key='-'.join(a[:-2]), trace=int(a[-2][1:]), draw=int(a[-1][1:]))
    rows.append(d)
D = pd.DataFrame(rows)
for c in 'generated noServer sent arrived expired served resultRx onTime onTimePct lostUpload lostResult'.split():
    D[c] = pd.to_numeric(D[c])
D['late'] = D.resultRx - D.onTime
P = ['noServer', 'lostUpload', 'expired', 'lostResult', 'late', 'onTime']
assert len(D) == 560 and (D[P].sum(axis=1) == D.generated).all()
Y = D.groupby(['key', 'trace']).onTimePct.mean().unstack()
G = D.pivot(index=['trace', 'draw'], columns='key', values='generated')


def holm(p):
    p = np.array(p); o = np.argsort(p); r = np.empty(len(p)); m = 0
    for i, j in enumerate(o):
        m = max(m, min(1, p[j] * (len(p) - i))); r[j] = m
    return r


k = 'base-k%d.cover'
F = {'each number of UAVs against one fewer': [(k % 1, 'base-none')] + [(k % (i + 1), k % i) for i in range(1, 5)],
     'plan method': [(k % 3, 'base-k3.kmeans'), (k % 3, 'base-k3.spread')],
     'nine subsets': [(s + '-k3.cover', s + '-none') for s in
                      ('n40', 'n80', 'n100', 'r2', 'r4', 'q0_018', 'q0_072', 'grid60', 'grid100')],
     'air range (added afterwards)': [('a400-k3.cover', k % 3), ('a600-k3.cover', k % 3)]}
for f, l in F.items():
    print(f)
    X = [(Y.loc[a] - Y.loc[b]).values for a, b in l]
    q = holm([stats.wilcoxon(x, zero_method='pratt').pvalue for x in X])
    for (a, b), x, p in zip(l, X, q):
        assert (G[a] == G[b]).all()
        n = len(x)
        print(f'  {a} - {b}: {x.mean():.2f} +- {stats.t.ppf(.975, n-1)*x.std(ddof=1)/n**.5:.2f}, Holm p {p:.4f}, above 0: {(x > 0).sum()}/{n}')
S = D.assign(**{c: 100 * D[c] / D.generated for c in P}).groupby(['key', 'trace'])[P].mean().groupby('key').mean()
print(S.round(1).to_string())
