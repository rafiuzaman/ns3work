"""Main-study settings, fixed before any main run (22 Dec 2026).
Base: 4 gateways, 8 km, 24 h, The Things Stack order, 300 devices that kept power."""
BASE = dict(g=4, R=8000, pol='tts', H=24, goff=0, curve=1)
ST = {
 'burst':      dict(bo='credit', dr='sf12'),
 'even7':      dict(bo='paced', dr='up'),
 'even12':     dict(bo='paced', dr='sf12'),
 'lmic':       dict(bo='lmic', dr='up'),
 'fix50up':    dict(bo='fix', fgap=50, dr='up'),
 'fix50sf12':  dict(bo='fix', fgap=50, dr='sf12'),
 'fix600up':   dict(bo='fix', fgap=600, fdbl=0, dr='up'),
 'fix600sf12': dict(bo='fix', fgap=600, fdbl=0, dr='sf12'),
 'quickdbl':   dict(bo='nwave', dr='nw'),
}
WIN = [0, 2, 5, 10, 20, 30, 60, 120]          # random start, minutes
S = []
def add(block, name, **k):
    a = dict(BASE); a.update(k); S.append(dict(block=block, name=name, args=a))

for reg in ('EU', 'IN'):
    for n in (100, 300, 1000, 3000):
        for off in (0, 1):
            for s, o in ST.items():
                add('A', f'{s}|{reg}|{n}|{off}', region=reg, n=n, goff=off, **o)
    for n in (1000, 3000):
        for sh in (0, .10, .25, .50, .75, 1.0):
            add('B', f'{sh}|{reg}|{n}', region=reg, n=n, bo='share', bshare=sh)
    for s in ('even7', 'fix50up'):
        for n in (300, 1000, 3000):
            for off in (0, 1):
                for w in WIN:
                    add('C', f'{s}|{reg}|{n}|{off}|{w}', region=reg, n=n, goff=off, spread=60*w, **ST[s])
    for t, o in {'n2000': dict(n=2000), 'n5000': dict(n=5000), 'r4km': dict(n=3000, R=4000), 'g6': dict(n=3000, g=6)}.items():
        for w in WIN:
            add('T', f'{t}|{reg}|{w}', region=reg, spread=60*w, **o, **ST['even7'])
    for g in (1, 2, 8):
        for p in ('tts', 'chirp', 'bal'):
            for w in (0, 30):
                add('D', f'{g}|{p}|{reg}|{w}', region=reg, n=3000, g=g, pol=p, spread=60*w, **ST['even7'])
    for sh in (.10, .25, .50):
        for w in (0, 30):
            n = round(3000*sh); add('E', f'{sh}|{reg}|{w}', region=reg, n=n, m=300+3000-n, spread=60*w, **ST['even7'])
    for gap in (30, 60, 180):
        for n in (300, 1000, 3000):
            add('F', f'gap{gap}|burst|{reg}|{n}', region=reg, n=n, gapc=gap, gapr=.2*gap, **ST['burst'])
    for c, o in {'noshadow': dict(sh=0), 'nocapture': dict(cap=0), 'r3km': dict(R=3000), 'data300s': dict(period=300), 'pathloss30': dict(ple=30, pl0=30.5)}.items():
        for s, w in (('burst', 0), ('even7', 0), ('even7', 30)):
            a = dict(ST[s]); a.update(o); add('F', f'{c}|{s}{"+30min" if w else ""}|{reg}|3000', region=reg, n=3000, spread=60*w, **a)
    # added before the main runs: the makers name no random part, our +/- timer value is an assumption
    for s in ('fix50up', 'fix600up'):
        for j in (0.1, 10, 60):
            add('F2', f'{s}|jitter{j}|{reg}|3000', region=reg, n=3000, jit2=j, **ST[s])
    full = dict(bo='exp', dr='best', step=8, gcap=300, spread=600)
    for v, o in {'full': {}, 'no_saved_sf': dict(dr='up'), 'no_doubling': dict(bf=1), 'no_random_start': dict(spread=0)}.items():
        for n in (1000, 3000):
            for off in (0, 1):
                a = dict(full); a.update(o); add('G', f'{v}|{reg}|{n}|{off}', region=reg, n=n, goff=off, **a)

def seeds(block): return range(401, 431) if block == 'T' else range(301, 331)
if __name__ == '__main__':
    from collections import Counter
    c = Counter(s['block'] for s in S); print(c, len(S), len(S)*30)
    assert len({(s['block'], s['name']) for s in S}) == len(S)
