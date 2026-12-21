#!/usr/bin/env python3
"""p7_select.py TUNE_CSV OUT_ENV -- apply the P7 tuning rule fixed on 9 Dec 2026 (before the runs):
for each policy family, the configuration with the highest mean on-time share over the 12 tuning cells (mix x rho x
seeds 101-103) wins; configurations within 0.5 points of the best are tied and the tie goes to the lowest mean
advertisement traffic (advKBps). Writes shell variables for p7_main_body.sh and a readable report next to OUT_ENV."""
import csv, os, re, sys
from collections import defaultdict

# stdlib only (VM 24's system Python may lack pandas)
acc = defaultdict(lambda: [0.0, 0.0, 0])
for r in csv.DictReader(open(sys.argv[1])):
    m = re.match(r'^T-n100-(eq|het)-r([\d.]+)-(.+)-s(\d+)$', r['id'])
    if not m:
        continue
    a = acc[m.group(3)]
    a[0] += float(r['onTimePct']); a[1] += float(r['advKBps']); a[2] += 1
fams = defaultdict(dict)
for cfg, (o, v, n) in acc.items():
    fams[cfg.split('-')[0]][cfg] = (o / n, v / n, n)
lines, env = [], {}
for fam in sorted(fams):
    t = fams[fam]
    short = {c: v[2] for c, v in t.items() if v[2] < 12}
    best = max(v[0] for v in t.values())
    tied = sorted([c for c, v in t.items() if v[0] >= best - 0.5], key=lambda c: (t[c][1], -t[c][0]))
    win = tied[0]
    lines.append(f'{fam}: winner {win} (on-time {t[win][0]:.2f}%, adv {t[win][1]:.2f} KB/s); best on-time {best:.2f}; '
                 f'tied {tied}' + (f'; INCOMPLETE {short}' if short else ''))
    for c in sorted(t, key=lambda c: -t[c][0]):
        lines.append(f'    {c:24s} on-time {t[c][0]:6.2f}  adv {t[c][1]:6.2f} KB/s  runs {t[c][2]}')
    p = dict(re.findall(r'([a-z])([\d.]+)', win.split('-', 1)[1])) if '-' in win else {}
    if fam == 'nearest': env['NEAR_I'] = p['i']
    elif fam == 'll': env['LL_I'] = p['i']
    elif fam == 'p2c': env['P2C_I'] = p['i']
    elif fam == 'wm': env['WM_A'], env['WM_B'] = p['a'], p['b']
    elif fam == 'alas': env['AL_T'], env['AL_M'], env['AL_G'] = p['t'], p['m'], p['g']
need = ['NEAR_I', 'LL_I', 'P2C_I', 'WM_A', 'WM_B', 'AL_T', 'AL_M', 'AL_G']
missing = [k for k in need if k not in env]
open(sys.argv[2] + '.report.txt', 'w').write('\n'.join(lines) + '\n')
print('\n'.join(lines))
if missing:
    sys.exit('missing ' + ' '.join(missing))
tmp = sys.argv[2] + '.tmp'
open(tmp, 'w').write(''.join(f'{k}={env[k]}\n' for k in need))
os.replace(tmp, sys.argv[2])
print('written', sys.argv[2], env)
