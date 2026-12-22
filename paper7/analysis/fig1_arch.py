#!/usr/bin/env python3
"""Fig. 1 of P7: end-to-end workflow of the study (drawn from scratch with matplotlib shapes; no third-party art).
Output: fig1_arch.pdf (vector) and fig1_arch.png (600 dpi), 160 mm wide (all text >= 8 pt at that size)."""
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Ellipse, Rectangle, FancyArrowPatch
plt.rcParams.update({'font.family': 'Liberation Sans', 'font.size': 8, 'pdf.fonttype': 42})

W, H = 160 / 25.4, 86 * 160 / 174 / 25.4   # 22 Dec: printed at 160 mm; coordinates stay 0-174
fig = plt.figure(figsize=(W, H)); ax = fig.add_axes([0, 0, 1, 1]); ax.set_xlim(0, 174); ax.set_ylim(0, 86); ax.axis('off')
PROC, PROCE = '#eef4fc', '#2f6fb3'      # process boxes
DATA, DATAE = '#f3f3f3', '#555555'      # data stores
ACC, ACCE = '#257de0', '#1b5ea8'        # accent (results)
FLOW = '#f47230'                        # thick flow arrows
SH = '#c8c8c8'


def box(x, y, w, h, title, lines=(), acc=False):
    ax.add_patch(FancyBboxPatch((x + 0.8, y - 0.8), w, h, boxstyle='round,pad=0,rounding_size=2.2', fc=SH, ec='none', zorder=1))
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle='round,pad=0,rounding_size=2.2', fc=ACC if acc else PROC,
                                ec=ACCE if acc else PROCE, lw=0.9, zorder=2))
    col = 'white' if acc else '#111111'
    rows = [(title, True)] + [(l, False) for l in lines]
    P = 3.7; top = y + h / 2 + P * (len(rows) - 1) / 2
    for i, (t, bold) in enumerate(rows):
        ax.text(x + w / 2, top - P * i, t, ha='center', va='center', fontsize=8.8 if bold else 8.0,
                fontweight='bold' if bold else 'normal', color=col, zorder=3)
    return (x, y, w, h)


def cyl(x, y, w, h, title, lines=()):
    e = 2.2
    ax.add_patch(Rectangle((x + 0.8, y - 0.8), w, h, fc=SH, ec='none', zorder=1))
    ax.add_patch(Rectangle((x, y), w, h, fc=DATA, ec='none', zorder=2))
    ax.plot([x, x], [y, y + h], color=DATAE, lw=0.9, zorder=3); ax.plot([x + w, x + w], [y, y + h], color=DATAE, lw=0.9, zorder=3)
    ax.add_patch(Ellipse((x + w / 2, y), w, 2 * e, fc=DATA, ec=DATAE, lw=0.9, zorder=2))
    ax.add_patch(Rectangle((x, y), w, 0.01, fc=DATA, ec='none', zorder=2))
    ax.add_patch(Ellipse((x + w / 2, y + h), w, 2 * e, fc='#e2e2e2', ec=DATAE, lw=0.9, zorder=3))
    rows = [(title, True)] + [(l, False) for l in lines]
    P = 3.4; top = y + h / 2 - 0.2 + P * (len(rows) - 1) / 2
    for i, (t, bold) in enumerate(rows):
        ax.text(x + w / 2, top - P * i, t, ha='center', va='center', fontsize=8.8 if bold else 8.0,
                fontweight='bold' if bold else 'normal', zorder=4)
    return (x, y - e, w, h + 2 * e)


def arrow(p, q, thick=True, rad=0.0):
    ax.add_patch(FancyArrowPatch(p, q, arrowstyle='-|>,head_length=2.6,head_width=1.6' if thick else '-|>,head_length=2,head_width=1.2',
                                 mutation_scale=1, lw=2.4 if thick else 0.9, color=FLOW if thick else '#555555',
                                 connectionstyle=f'arc3,rad={rad}', zorder=5, shrinkA=0, shrinkB=0))


def R(b): return (b[0] + b[2], b[1] + b[3] / 2)
def L(b): return (b[0], b[1] + b[3] / 2)
def T(b): return (b[0] + b[2] / 2, b[1] + b[3])
def B(b): return (b[0] + b[2] / 2, b[1])


# ---- row 1: scenario construction ----
y1 = 63
ax.add_patch(Ellipse((9, y1 + 7), 13, 8, fc='white', ec='#333333', lw=1.0, zorder=2))
ax.text(9, y1 + 7, 'Start', ha='center', va='center', fontsize=8.8, fontweight='bold', zorder=3)
s = (2.5, y1 + 3, 13, 8)
m1 = cyl(22, y1 - 0.5, 30, 16, 'Road maps', ['1 km grid;', 'Hyderabad (OSM)'])
p1 = box(59, y1 + 0.5, 31, 14, 'SUMO 1.28', ['vehicle traces,', 'busy roads weighted'])
m2 = cyl(97, y1 - 0.5, 26, 16, 'Traces', ['61–151 vehicles,', 'one per seed'])
p2 = box(130, y1 + 0.5, 41, 14, 'ns-3.48 VEC model', ['802.11p, Nakagami, OLSR,', '4 RSU edge servers'])
arrow((15.5, y1 + 7), L(m1)); arrow(R(m1), L(p1)); arrow(R(p1), L(m2)); arrow(R(m2), L(p2))

# ---- row 2: policies, tuning and training ----
y2 = 36
p3 = box(130, y2, 41, 15, 'Selection policies', ['Nearest, LL, P2C, WM,', 'ALAS, ablations, ALAS-PI'])
p4 = box(86, y2, 37, 15, 'Tuning', ['seeds 101–103,', 'rule set in advance'])
p5 = box(42, y2, 37, 15, 'ALAS-DQN training', ['ns3-ai, 100 episodes', 'same adverts as ALAS'])
m3 = cyl(5, y2 - 0.5, 30, 16, 'Q-network', ['final weights', '(10–32–32–1)'])
arrow(B(p2), T(p3)); arrow(L(p3), R(p4)); arrow(L(p4), R(p5)); arrow(L(p5), R(m3))

# ---- row 3: evaluation and analysis ----
y3 = 10.5
p6 = box(5, y3, 38, 15, 'Evaluation runs', ['seeds 11–20,', '2,260 paired runs'])
m4 = cyl(49, y3 - 0.5, 31, 16, 'Per-run records', ['on-time share,', 'delay, loss, herding'])
p7 = box(85, y3, 38, 15, 'Paired statistics', ['mean, 95% CI,', 'Wilcoxon, Holm'])
p8 = box(130, y3, 41, 15, 'Results', ['finding, comparison,', 'recommendations'], acc=True)
arrow(B(m3), T(p6)); arrow(R(p6), L(m4)); arrow(R(m4), L(p7)); arrow(R(p7), L(p8))
# thin link: tuned settings also feed the evaluation
arrow((104.5, y2), (24, y3 + 15), thick=False, rad=0.12)
ax.text(70, 30.5, 'tuned settings', fontsize=8, color='#444444', ha='center', style='italic')

# ---- legend ----
lx, ly = 3, 0.6
ax.add_patch(Rectangle((lx, ly), 168, 5.4, fc='white', ec='#999999', lw=0.6, zorder=1))
ax.add_patch(Ellipse((lx + 5, ly + 2.7), 6, 3.4, fc='white', ec='#333333', lw=0.8)); ax.text(lx + 9.5, ly + 2.7, 'start', va='center', fontsize=8)
ax.add_patch(FancyBboxPatch((lx + 22, ly + 1.2), 7, 3, boxstyle='round,pad=0,rounding_size=1', fc=PROC, ec=PROCE, lw=0.8))
ax.text(lx + 31, ly + 2.7, 'process step', va='center', fontsize=8)
ax.add_patch(Rectangle((lx + 53, ly + 1.3), 6, 2.8, fc=DATA, ec=DATAE, lw=0.8)); ax.text(lx + 61, ly + 2.7, 'data / files', va='center', fontsize=8)
ax.add_patch(FancyBboxPatch((lx + 82, ly + 1.2), 7, 3, boxstyle='round,pad=0,rounding_size=1', fc=ACC, ec=ACCE, lw=0.8))
ax.text(lx + 91, ly + 2.7, 'output', va='center', fontsize=8)
ax.add_patch(FancyArrowPatch((lx + 106, ly + 2.7), (lx + 118, ly + 2.7), arrowstyle='-|>,head_length=2.2,head_width=1.4',
                             mutation_scale=1, lw=2.2, color=FLOW)); ax.text(lx + 120, ly + 2.7, 'main flow', va='center', fontsize=8)
ax.add_patch(FancyArrowPatch((lx + 138, ly + 2.7), (lx + 148, ly + 2.7), arrowstyle='-|>,head_length=2,head_width=1.2',
                             mutation_scale=1, lw=0.9, color='#555555')); ax.text(lx + 150, ly + 2.7, 'settings', va='center', fontsize=8)
fig.savefig('fig1_arch.pdf'); fig.savefig('fig1_arch.png', dpi=600)
print('ok')
