#!/usr/bin/env python3
"""p7_figures.py -- Paper 7 result figures (drawn from our own runs; 19 Dec 2026).
Input: main-results.csv. Output: figs/fig2_adverts, fig3_cells, fig4_effects, fig5_subsets (.pdf vector + .png 600 dpi); Liberation Sans (Arial metrics), text 8 pt at printed size.
Gray-safe: baselines are grays with distinct markers/hatches; ALAS blue, ALAS-DQN violet, ALAS-PI black open marker."""
import os, numpy as np, pandas as pd, matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from scipy import stats as st

os.makedirs('figs', exist_ok=True)
plt.rcParams.update({'font.family': 'Liberation Sans', 'font.size': 8, 'axes.titlesize': 8, 'axes.labelsize': 8,
                     'xtick.labelsize': 8, 'ytick.labelsize': 8, 'legend.fontsize': 8, 'axes.spines.top': False,
                     'axes.spines.right': False, 'axes.linewidth': 0.6, 'xtick.major.width': 0.6,
                     'ytick.major.width': 0.6, 'grid.linewidth': 0.4, 'grid.color': '#dddddd', 'pdf.fonttype': 42})
TXT2 = '#555555'
STY = {  # label, color, marker, hatch
    'nearest': ('Nearest', '#3a3a3a', 's', '////'),
    'll': ('Least load', '#7a7a7a', 'v', '....'),
    'p2c': ('Power of two', '#a8a8a8', '^', 'xx'),
    'wm': ('Weighted metric', '#5c5c5c', 'D', '\\\\\\\\'),
    'alas': ('ALAS', '#257de0', 'o', ''),
    'dqn': ('ALAS-DQN', '#6a4ce2', 'P', ''),
    'oracle': ('ALAS-PI', '#000000', 'o', ''),
}
COL1, COL2 = 84 / 25.4, 160 / 25.4   # 22 Dec: drawn at the printed width (16 cm text width), all text >= 8 pt

d = pd.read_csv('main-results.csv')
def parse(i):
    t = i.split('-'); rec = dict(set=t[0], map=t[1], n=int(t[2][1:]), mix=t[3], rho=float(t[4][1:]),
                                 seed=int(t[-1][1:]), dl=3.0); rest = t[5:-1]
    if t[0] == 'D': rec['dl'] = float(rest[0][1:]); rest = rest[1:]
    rec['pol'] = '-'.join(rest); return rec
P = pd.DataFrame([parse(i) for i in d.id]); d = pd.concat([d.drop(columns=['rho', 'set'], errors='ignore'), P], axis=1)
key = ['set', 'map', 'n', 'mix', 'rho', 'dl', 'seed']
def tci(x):
    x = np.asarray(x, float); h = st.t.ppf(.975, len(x) - 1) * x.std(ddof=1) / np.sqrt(len(x)); return x.mean(), h
def save(fig, name):
    fig.savefig(f'figs/{name}.pdf', bbox_inches='tight'); fig.savefig(f'figs/{name}.png', dpi=600, bbox_inches='tight')
    plt.close(fig)

# ---------- Fig. 2: advert interval / theta sweep (W set + same core cell) ----------
w = d[d['set'] == 'W'].groupby('pol')[['onTimePct', 'advKBps', 'herd']].mean()
core = d[(d['set'] == 'C') & (d['map'] == 'grid') & (d['n'] == 100) & (d['mix'] == 'het') & (d['rho'] == 0.9)]
cm = core.groupby('pol')[['onTimePct', 'advKBps', 'herd']].mean()
fig, ax = plt.subplots(1, 2, figsize=(COL2, 2.5), gridspec_kw={'width_ratios': [1.35, 1]})
a = ax[0]
ivs = [1, 2, 5, 10]; L = w.loc[[f'll-i{i}' for i in ivs]]
a.plot(L.advKBps, L.onTimePct, '-', color=STY['ll'][1], lw=1.2, marker='v', ms=5, mec='white', mew=0.6, label='Least load')
for i, (x, y) in zip(ivs, zip(L.advKBps, L.onTimePct)):
    a.annotate(f'{i} s', (x, y), textcoords='offset points', xytext=(4, -9), fontsize=8, color=TXT2)
th = ['0.15', '0.3', '0.6', '1.2']; A = w.loc[[f'alas-t{t}' for t in th]]
a.plot(A.advKBps, A.onTimePct, '-', color=STY['alas'][1], lw=1.2, marker='o', ms=5, mec='white', mew=0.6, label='ALAS')
for t, (x, y) in zip(th, zip(A.advKBps, A.onTimePct)):
    a.annotate(f'\u03b8={t}', (x, y), textcoords='offset points', xytext=(-6, -11) if t == '0.15' else (-6, 6),
               fontsize=8, color=TXT2)
for p in ['nearest', 'wm', 'p2c']:
    a.plot(cm.loc[p, 'advKBps'], cm.loc[p, 'onTimePct'], linestyle='none', marker=STY[p][2], color=STY[p][1], ms=6,
           mec='white', mew=0.6, label=STY[p][0])
a.set_xlabel('Advert load (KB/s)'); a.set_ylabel('On-time share (%)'); a.set_ylim(30, 75); a.set_xlim(0, 21)
a.grid(axis='y'); a.set_title('(a) On-time share against advert load', loc='left')
a.legend(frameon=False, loc='lower right', ncol=2, handletextpad=0.4, columnspacing=0.8)
b = ax[1]
b.plot(ivs, L.herd, '-', color=STY['ll'][1], lw=1.2, marker='v', ms=5, mec='white', mew=0.6)
b.annotate('Least load', (ivs[-1], L.herd.iloc[-1]), textcoords='offset points', xytext=(-48, 4), fontsize=8, color=TXT2)
for p, lab, dy in [('nearest', 'Nearest (5 s)', -9), ('alas', 'ALAS (\u03b8=0.6)', 4)]:
    b.axhline(cm.loc[p, 'herd'], color=STY[p][1], lw=1, ls='--' if p == 'nearest' else '-')
    b.annotate(lab, (10, cm.loc[p, 'herd']), textcoords='offset points', xytext=(-52, dy), fontsize=8, color=TXT2)
b.set_xscale('log'); b.set_xticks(ivs); b.set_xticklabels([str(i) for i in ivs]); b.minorticks_off()
b.set_xlabel('Least-load advert interval (s)'); b.set_ylabel('Herding index'); b.set_ylim(0.45, 0.95); b.grid(axis='y')
b.set_title('(b) Herding against advert interval', loc='left')
fig.tight_layout(w_pad=2); save(fig, 'fig2_adverts')

# ---------- Fig. 3: core on-time share per cell ----------
C = d[d['set'] == 'C']; pols = ['nearest', 'll', 'p2c', 'wm', 'alas', 'dqn', 'oracle']
fig, ax = plt.subplots(1, 2, figsize=(COL2, 2.9), sharey=True)
for k, (m, ns, ttl) in enumerate([('grid', [60, 100], '(a) Grid map'), ('hyd', [100, 150], '(b) Hyderabad map')]):
    a = ax[k]; cells = [(n, mx, r) for n in ns for mx in ['eq', 'het'] for r in [0.6, 0.9]]
    off = np.linspace(-0.3, 0.3, len(pols))
    for j, p in enumerate(pols):
        ys = [C[(C['map'] == m) & (C['n'] == n) & (C['mix'] == mx) & (C['rho'] == r) & (C.pol == p)].onTimePct.mean()
              for n, mx, r in cells]
        lab, col, mk, _ = STY[p]
        a.plot(np.arange(len(cells)) + off[j], ys, linestyle='none', marker=mk, ms=4.2, color=col if p != 'oracle' else 'white',
               mec=col if p == 'oracle' else 'white', mew=0.9 if p == 'oracle' else 0.4, label=lab, zorder=3)
    a.set_xticks(range(len(cells)))
    a.set_xticklabels([f"{n}\n{'Eq' if mx == 'eq' else 'Het'}\n{r}" for n, mx, r in cells], fontsize=8)
    for x in np.arange(len(cells) - 1) + 0.5: a.axvline(x, color='#eeeeee', lw=0.5, zorder=0)
    a.grid(axis='y'); a.set_title(ttl, loc='left'); a.set_xlim(-0.6, len(cells) - 0.4)
ax[0].set_ylabel('On-time share (%)')
fig.text(0.5, -0.01, 'Vehicles / server capacities / load \u03c1', ha='center', fontsize=8)
h, l = ax[0].get_legend_handles_labels()
fig.legend(h, l, loc='upper center', ncol=7, frameon=False, bbox_to_anchor=(0.5, 1.06), handletextpad=0.3, columnspacing=1.0)
fig.tight_layout(); save(fig, 'fig3_cells')

# ---------- Fig. 4: paired differences (pooled core, 160 units) ----------
W_ = C.pivot_table(index=key, columns='pol', values='onTimePct')
rows = [('ALAS \u2212 Nearest', W_.alas - W_.nearest, 'b'), ('ALAS \u2212 Weighted metric', W_.alas - W_.wm, 'b'),
        ('ALAS \u2212 Least load', W_.alas - W_.ll, 'b'), ('ALAS \u2212 Power of two', W_.alas - W_.p2c, 'b'),
        ('ALAS \u2212 ALAS-PI', W_.alas - W_.oracle, 'b'), None,
        ('Delivery term', W_.alas - W_['alas-norel'], 'a'), ('Adaptive adverts', W_.alas - W_['alas-noadapt'], 'a'),
        ('Age correction', W_.alas - W_['alas-noage'], 'a'), ('Tie-break', W_.alas - W_['alas-notie'], 'a'), None,
        ('ALAS-DQN \u2212 ALAS, grid', (W_.dqn - W_.alas).xs('grid', level='map'), 'q'),
        ('ALAS-DQN \u2212 ALAS, Hyderabad', (W_.dqn - W_.alas).xs('hyd', level='map'), 'q'),
        ('ALAS-DQN \u2212 ALAS, pooled', W_.dqn - W_.alas, 'q')]
colr = {'b': STY['alas'][1], 'a': '#3a3a3a', 'q': STY['dqn'][1]}
fig, a = plt.subplots(figsize=(COL1, 3.5)); ylab = []; y = 0; ys = []
for r in rows:
    if r is None: y += 0.6; continue
    mu, h = tci(r[1].values)
    a.errorbar(mu, -y, xerr=h, fmt='o', ms=4, color=colr[r[2]], mec='white', mew=0.5, elinewidth=1.2, capsize=0)
    a.annotate(f'{mu:+.2f}'.replace('-', '\u2212'), (mu + h, -y), textcoords='offset points', xytext=(4, -2.5), fontsize=8, color=TXT2)
    ys.append(-y); ylab.append(r[0]); y += 1
a.set_yticks(ys); a.set_yticklabels(ylab); a.axvline(0, color='#888888', lw=0.7)
a.set_xlabel('Paired difference in on-time share (points)'); a.set_xlim(-4, 23); a.grid(axis='x')
import matplotlib.transforms as mtr
tr = mtr.blended_transform_factory(fig.transFigure, a.transData)
for txt, yy in [('Against baselines', ys[0]), ('Gain from each ALAS component', ys[5]), ('Learned variant', ys[9])]:
    a.text(0.01, yy + 0.62, txt, transform=tr, fontsize=8, fontweight='bold', color='#222222', va='center')
a.set_ylim(ys[-1] - 0.6, ys[0] + 1.0)
fig.tight_layout(); save(fig, 'fig4_effects')

# ---------- Fig. 5: robustness subsets ----------
subs = [('N', dict(), 'Denser\n(150 veh.)'), ('S', dict(rho=0.6), 'Shadowing\n\u03c1 0.6'),
        ('S', dict(rho=0.9), 'Shadowing\n\u03c1 0.9'), ('R', dict(), 'AODV\nrouting'),
        ('D', dict(dl=2.0), 'Deadline\n2 s'), ('D', dict(dl=4.0), 'Deadline\n4 s')]
sp = ['nearest', 'wm', 'alas', 'dqn', 'oracle']; bw = 0.15
fig, a = plt.subplots(figsize=(COL2, 2.5))
for j, p in enumerate(sp):
    mus, hs = [], []
    for s, f, _ in subs:
        q = d[(d['set'] == s) & (d.pol == p)]
        for k, v in f.items(): q = q[q[k] == v]
        mu, h = tci(q.onTimePct.values); mus.append(mu); hs.append(h)
    lab, col, _, hat = STY[p]; x = np.arange(len(subs)) + (j - 2) * (bw + 0.02)
    if p == 'oracle':
        a.bar(x, mus, bw, color='white', edgecolor='black', lw=0.8, label=lab)
    else:
        a.bar(x, mus, bw, color=col, edgecolor='white', lw=0.5, hatch=hat, label=lab)
    a.errorbar(x, mus, yerr=hs, fmt='none', ecolor='#222222', elinewidth=0.7, capsize=0)
a.set_xticks(range(len(subs))); a.set_xticklabels([s[2] for s in subs]); a.set_ylabel('On-time share (%)')
a.set_ylim(0, 90); a.grid(axis='y'); a.set_axisbelow(True)
a.legend(frameon=False, ncol=5, loc='upper center', bbox_to_anchor=(0.5, 1.13), handletextpad=0.4)
fig.tight_layout(); save(fig, 'fig5_subsets')
print('figures written')
