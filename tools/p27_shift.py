#!/usr/bin/env python3
"""p27_shift.py NET OUT.tcl SEED NVEH PERIOD [SIMTIME] -- Hyderabad traffic whose busy district moves.
80% of the vehicles (followers) keep driving to random destinations inside the active district; 20% drive anywhere. The active
district alternates between A and B every PERIOD s; PERIOD 0 = steady: a follower draws A or B at random for every trip, so the
long-run share of A and B is the same as with alternation. Each follower reacts to a change after a random 0-20 s.
SUMO is driven through TraCI, so routes follow the road network. Output: ns-2 mobility (one setdest per vehicle and second)."""
import os, sys, random, math
H = os.environ['SUMO_HOME']; sys.path.insert(0, H + '/tools')
import sumolib, traci
net_f, out, seed, N, P = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), float(sys.argv[5])
T = float(sys.argv[6]) if len(sys.argv) > 6 else 620.0
RAD = 450.0
CEN = [tuple(float(v) for v in c.split(':')) for c in os.environ.get('DIST', '950:1650,1800:1300').split(',')]   # any number of districts
rng = random.Random(seed); net = sumolib.net.readNet(net_f)
def mid(e):
    s = e.getShape(); return (s[0][0] + s[-1][0]) / 2, (s[0][1] + s[-1][1]) / 2
good = [e for e in net.getEdges() if e.allows('passenger') and e.getLength() > 15 and e.getFunction() != 'internal']
# keep edges from which and to which the largest strongly connected part is reachable
def reach(start, nxt):
    seen, st = {start.getID()}, [start]
    while st:
        for f in nxt(st.pop()):
            if f.getID() not in seen and f.allows('passenger'): seen.add(f.getID()); st.append(f)
    return seen
scc = set()
for root in random.Random(0).sample(good, min(25, len(good))):
    if root.getID() in scc: continue
    c = reach(root, lambda e: list(e.getOutgoing())) & reach(root, lambda e: list(e.getIncoming()))
    if len(c) > len(scc): scc = c
good = [e for e in good if e.getID() in scc]
def near(c): return [e for e in good if math.hypot(mid(e)[0] - c[0], mid(e)[1] - c[1]) <= RAD]
D = [near(c) for c in CEN]
if min(len(d) for d in D) < 20: sys.exit(f'districts too small: {[len(d) for d in D]}')
wt = lambda L: [e.getLength() * e.getLaneNumber() * e.getSpeed() for e in L]
W = [wt(d) for d in D]; WG = wt(good)
follower = [i < round(0.8 * N) for i in range(N)]; rng.shuffle(follower)
lag = [rng.uniform(0, 20) for _ in range(N)]
def active(i, t):
    if P <= 0: return rng.randrange(len(D))
    return int(max(0.0, t - lag[i]) // P) % len(D)
def dest(i, t):
    if follower[i]: k = active(i, t); return rng.choices(D[k], W[k])[0].getID()
    return rng.choices(good, WG)[0].getID()
traci.start([H + '/bin/sumo', '-n', net_f, '--step-length', '1', '--seed', str(seed), '--time-to-teleport', '120',
             '--no-step-log', 'true', '--no-warnings', 'true', '--ignore-route-errors', 'true', '--device.rerouting.probability', '1', '--device.rerouting.period', '30', '--tls.all-off', 'true'])
last, first, rows, cur = {}, {}, [], {}
want = {i: i * 20.0 / N for i in range(N)}
nre = 0
for step in range(int(T)):
    t = float(step)
    for i in [i for i in want if want[i] <= t]:
        for _ in range(30):
            o, d = dest(i, 0.0), dest(i, 0.0); r = traci.simulation.findRoute(o, d)
            if o != d and r.edges: break
        else: continue
        traci.route.add(f'r{i}', r.edges); traci.vehicle.add(str(i), f'r{i}', departLane='best', departPos='random_free', departSpeed='0'); del want[i]
        cur[i] = active(i, 0.0) if follower[i] and P > 0 else None
    traci.simulationStep()
    for vs in traci.vehicle.getIDList():
        i = int(vs); x, y = traci.vehicle.getPosition(vs); sp = traci.vehicle.getSpeed(vs)
        if x < 0 or y < 0: continue   # being teleported
        if i not in first: first[i] = (x, y)
        rows.append((t, i, x, y, last.get(i, sp))); last[i] = sp
        rt = traci.vehicle.getRoute(vs); k = traci.vehicle.getRouteIndex(vs)
        need = k >= 0 and len(rt) - k <= 3
        if follower[i] and P > 0 and active(i, t) != cur.get(i): need = True; cur[i] = active(i, t)
        if need:
            for _ in range(8):
                try: traci.vehicle.changeTarget(vs, dest(i, t)); nre += 1; break
                except traci.TraCIException: pass
traci.close()
ids = {v: k for k, v in enumerate(sorted(first))}
prev = {}
with open(out + '.part', 'w') as f:
    for i in sorted(first): f.write(f'$node_({ids[i]}) set X_ {first[i][0]:.2f}\n$node_({ids[i]}) set Y_ {first[i][1]:.2f}\n$node_({ids[i]}) set Z_ 0\n')
    for t, i, x, y, sp in rows:
        # ns-2 semantics: during (t-1, t] the vehicle drives from its previous to its new position
        if i in prev:
            px, py = prev[i]; d = math.hypot(x - px, y - py); v = max(d, 0.02)
            if v < 60: f.write(f'$ns_ at {max(0.0, t):.1f} "$node_({ids[i]}) setdest {x:.2f} {y:.2f} {v:.2f}"\n')
        prev[i] = (x, y)
os.replace(out + '.part', out)
seen = {}
for t, i, x, y, sp in rows: seen[i] = seen.get(i, 0) + 1
print(f'{out} vehicles {len(first)} mean presence {sum(seen.values())/len(seen)/T:.2f} reroutes {nre} districts {[len(d) for d in D]}')
