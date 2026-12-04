#!/usr/bin/env python3
"""legato_agent.py -- Paper 18 (LEGATO): train the gateway-selection policy through the ns3-ai Gym
interface. numpy only (the workstation VM has no internet, so no PyTorch).

One shared policy for all sources (parameter sharing). Each Gym step is one gateway decision of one
source. The observation holds the source id and, for each of MAX_GW gateway slots, a valid flag and
N_FEAT features of that gateway as the source sees it (advertised load fields, its own delivery
feedback). The agent scores every valid gateway with the same Q-network (N_FEAT -> h -> h -> 1, tanh)
and picks the best one (epsilon-greedy while training). The reward that arrives with a step belongs
to the previous decision of the same source, so transitions are paired by the source id:
(s_prev, a_prev, r, s_now). With gamma > 0 the target is r + gamma * max_valid Q_target(s_now).

Episodes draw the mobility model, the load and the backhaul scenario at random (training seeds 101+,
disjoint from the evaluation seeds). With --randomize P (job 061, 30 Nov 2026), an episode uses, with
probability P, a randomly drawn network instead of one of the four named scenarios: 2, 3 or 4 gateways,
per-gateway backhaul rate, delay and loss drawn from fixed grids, sometimes a one-way backhaul change
(rate drop or loss rise, never restored), and the node speed range drawn from --speeds. The grids never
reproduce the backhaul settings of the unseen evaluation settings (gw2, gw4, mix, flap). After every episode the weights are written in the text format of
the C++ Mlp class (policy legato), and the state is saved for --resume.

  python legato_agent.py --ns3 ~/ns-allinone-3.48/ns-3.48 --episodes 60 --out ~/p18data/train
"""
import argparse, os, sys, time
import numpy as np

MAX_GW, N_FEAT = 4, 14
OBS_LEN = 1 + MAX_GW * (1 + N_FEAT)

# backhaul scenarios drawn per training episode (rate/delay/loss per gateway, optional change)
SCENARIOS = {
    # gateways: 0 = left edge, 1 = centre (closest to most nodes), 2 = right edge
    'het': dict(bhRate='512kbps,128kbps,512kbps', bhDelay='20ms,80ms,20ms', bhLoss='0,0,0', bhEvent='none'),
    'lossy': dict(bhRate='1Mbps,1Mbps,1Mbps', bhDelay='20ms,20ms,20ms', bhLoss='0,0.2,0', bhEvent='none'),
    'shift': dict(bhRate='512kbps,512kbps,512kbps', bhDelay='20ms,20ms,20ms', bhLoss='0,0,0',
                  bhEvent='150:1:64kbps:'),
    'equal': dict(bhRate='512kbps,512kbps,512kbps', bhDelay='20ms,20ms,20ms', bhLoss='0,0,0', bhEvent='none'),
}


# defaults that every episode resets (the Gym env keeps the settings of the previous episode)
BASE = dict(numGw=3, speedMin=1, speedMax=5)
RATES = ['128kbps', '256kbps', '512kbps', '1Mbps']
DELAYS = [10, 30, 50, 70, 90]          # ms; never 20/40/60/80, the delays of the evaluation settings
LOSSES = [0.05, 0.15, 0.25]           # never 0.1 or 0.2


def random_network(rng, speeds):
    g = int(rng.choice([2, 3, 4]))
    rate = [str(rng.choice(RATES)) for _ in range(g)]
    delay = ['%dms' % int(rng.choice(DELAYS)) for _ in range(g)]
    loss = [str(rng.choice(LOSSES)) if rng.random() < 0.3 else '0' for _ in range(g)]
    ev = 'none'
    if rng.random() < 0.3:
        t = int(rng.choice([100, 150, 200])); k = int(rng.integers(g))
        ev = ('%d:%d:64kbps:' % (t, k)) if rng.random() < 0.5 else ('%d:%d::0.3' % (t, k))
    lo, hi = speeds[rng.integers(len(speeds))]
    d = dict(numGw=g, bhRate=','.join(rate), bhDelay=','.join(delay), bhLoss=','.join(loss), bhEvent=ev,
             speedMin=lo, speedMax=hi)
    tag = 'rnd%d' % g + ('e' if ev != 'none' else '') + '-v%g' % hi
    return tag, d


class QNet:
    def __init__(self, sizes, rng):
        self.sizes = sizes
        self.W, self.b = [], []
        for i in range(len(sizes) - 1):
            lim = np.sqrt(6.0 / (sizes[i] + sizes[i + 1]))
            self.W.append(rng.uniform(-lim, lim, (sizes[i + 1], sizes[i])))
            self.b.append(np.zeros(sizes[i + 1]))
        self.m = [np.zeros_like(p) for p in self.W + self.b]
        self.v = [np.zeros_like(p) for p in self.W + self.b]
        self.t = 0

    def forward(self, x):
        acts = [x]
        a = x
        for i, (W, b) in enumerate(zip(self.W, self.b)):
            z = a @ W.T + b
            a = z if i == len(self.W) - 1 else np.tanh(z)
            acts.append(a)
        return a, acts

    def train_step(self, x, target, lr=1e-3, b1=0.9, b2=0.999):
        q, acts = self.forward(x)
        n = x.shape[0]
        err = q[:, 0] - target
        d = (2.0 * err / n)[:, None]
        gW, gb = [None] * len(self.W), [None] * len(self.b)
        for i in range(len(self.W) - 1, -1, -1):
            gW[i] = d.T @ acts[i]
            gb[i] = d.sum(0)
            if i > 0:
                d = (d @ self.W[i]) * (1 - acts[i] ** 2)
        self.t += 1
        for k, (p, gk) in enumerate(zip(self.W + self.b, gW + gb)):
            gk = np.clip(gk, -5, 5)
            self.m[k] = b1 * self.m[k] + (1 - b1) * gk
            self.v[k] = b2 * self.v[k] + (1 - b2) * gk * gk
            p -= lr * (self.m[k] / (1 - b1 ** self.t)) / (np.sqrt(self.v[k] / (1 - b2 ** self.t)) + 1e-8)
        return float(np.mean(err ** 2))

    def copy(self):
        q = QNet.__new__(QNet)
        q.sizes = list(self.sizes)
        q.W = [w.copy() for w in self.W]
        q.b = [b.copy() for b in self.b]
        q.m = [np.zeros_like(p) for p in q.W + q.b]
        q.v = [np.zeros_like(p) for p in q.W + q.b]
        q.t = 0
        return q


class Normaliser:
    def __init__(self):
        self.n, self.mu, self.m2 = 0, np.zeros(N_FEAT), np.zeros(N_FEAT)
        self.frozen = False

    def update(self, x):
        if self.frozen:
            return
        for row in np.atleast_2d(x):
            self.n += 1
            d = row - self.mu
            self.mu += d / self.n
            self.m2 += d * (row - self.mu)

    @property
    def sd(self):
        return np.sqrt(self.m2 / max(1, self.n - 1)) + 1e-6

    def __call__(self, x):
        return (x - self.mu) / self.sd


def parse(obs):
    x = np.asarray(obs, float)
    agent = int(round(x[0]))
    blocks = x[1:].reshape(MAX_GW, 1 + N_FEAT)
    return agent, blocks[:, 0] > 0.5, blocks[:, 1:].copy()


def save_model(path, net, norm):
    with open(path + '.tmp', 'w') as f:
        f.write(' '.join(str(s) for s in net.sizes) + '\n')
        for W, b in zip(net.W, net.b):
            f.write(' '.join('%.9g' % v for v in W.ravel()) + '\n')
            f.write(' '.join('%.9g' % v for v in b) + '\n')
        f.write(' '.join('%.9g' % v for v in norm.mu) + '\n')
        f.write(' '.join('%.9g' % v for v in norm.sd) + '\n')
    os.replace(path + '.tmp', path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ns3', required=True)
    ap.add_argument('--target', default='legato-iim')
    ap.add_argument('--out', required=True)
    ap.add_argument('--episodes', type=int, default=60)
    ap.add_argument('--simTime', type=float, default=300)
    ap.add_argument('--hidden', type=int, default=32)
    ap.add_argument('--gamma', type=float, default=0.8)
    ap.add_argument('--lr', type=float, default=1e-3)
    ap.add_argument('--batch', type=int, default=64)
    ap.add_argument('--buffer', type=int, default=100000)
    ap.add_argument('--warmup', type=int, default=1000)
    ap.add_argument('--epsStart', type=float, default=1.0)
    ap.add_argument('--epsEnd', type=float, default=0.05)
    ap.add_argument('--epsSteps', type=int, default=40000)
    ap.add_argument('--targetEvery', type=int, default=1000)
    ap.add_argument('--loads', default='2,4,6')
    ap.add_argument('--mobility', default='rwp,rd,gm')
    ap.add_argument('--scenarios', default='het,lossy,shift,equal')
    ap.add_argument('--seed', type=int, default=7)
    ap.add_argument('--resume', action='store_true')
    ap.add_argument('--maxSteps', type=int, default=0)
    ap.add_argument('--runBase', type=int, default=101, help='ns-3 RngRun of the first episode')
    ap.add_argument('--randomize', type=float, default=0.0,
                    help='probability that an episode uses a randomly drawn network (0 = named scenarios only)')
    ap.add_argument('--speeds', default='1-5',
                    help='speed ranges for randomized episodes, e.g. 1-5,1-5,2-10,3-15 (repeat = weight)')
    ap.add_argument('--extra', default='', help='extra ns-3 settings for every episode, k=v;k=v '
                    '(ablations: featMask=2,3,5 | rwSwitch=0 | rwNet=0 | feedback=off)')
    a = ap.parse_args()

    import gymnasium as gym
    import types
    try:
        import ray.rllib.env.multi_agent_env  # noqa: F401
    except ImportError:
        for name in ('ray', 'ray.rllib', 'ray.rllib.env', 'ray.rllib.env.multi_agent_env'):
            sys.modules.setdefault(name, types.ModuleType(name))
        sys.modules['ray.rllib.env.multi_agent_env'].MultiAgentEnv = object
    import ns3ai_gym_env  # noqa: F401

    a.out = os.path.abspath(os.path.expanduser(a.out))  # ns3ai_utils chdirs to the ns-3 tree
    os.makedirs(a.out, exist_ok=True)
    rng = np.random.default_rng(a.seed)
    net = QNet([N_FEAT, a.hidden, a.hidden, 1], rng)
    norm = Normaliser()
    state_path = os.path.join(a.out, 'state.npz')
    log_path = os.path.join(a.out, 'train-log.csv')
    ep0, step = 0, 0
    B = a.buffer
    bS = np.zeros((B, N_FEAT)); bR = np.zeros(B); bS2 = np.zeros((B, MAX_GW, N_FEAT)); bM2 = np.zeros((B, MAX_GW), bool)
    nbuf = pbuf = 0
    if a.resume and os.path.exists(state_path):
        s = np.load(state_path, allow_pickle=True)
        net.W = list(s['W']); net.b = list(s['b'])
        norm.n, norm.mu, norm.m2, norm.frozen = int(s['nn']), s['mu'], s['m2'], bool(s['frozen'])
        ep0, step = int(s['ep']), int(s['step'])
        k = int(s['nbuf']); bS[:k], bR[:k], bS2[:k], bM2[:k] = s['bS'], s['bR'], s['bS2'], s['bM2']
        nbuf, pbuf = k, k % B
        print('resumed at episode', ep0, 'step', step, flush=True)
    if not os.path.exists(log_path):
        open(log_path, 'w').write('ep,scenario,mobility,cbrRate,run,steps,meanReward,switchShare,eps,loss,wall\n')
    tnet = net.copy()

    loads = [float(x) for x in a.loads.split(',')]
    mobs = a.mobility.split(',')
    scens = a.scenarios.split(',')
    extra = dict(kv.split('=', 1) for kv in a.extra.split(';') if '=' in kv)
    speeds = [tuple(float(v) for v in x.split('-')) for x in a.speeds.split(',')]
    settings = {'policy': 'gym', 'simTime': a.simTime, 'mobility': mobs[0], 'cbrRate': loads[0], 'RngRun': a.runBase}
    settings.update(SCENARIOS[scens[0]])
    settings.update(extra)
    print('extra settings:', extra, 'runBase', a.runBase, 'seed', a.seed, flush=True)
    env = gym.make('ns3ai_gym_env/Ns3-v0', targetName=a.target, ns3Path=a.ns3, ns3Settings=settings)
    ue = env.unwrapped
    for ep in range(ep0, a.episodes):
        mob = mobs[rng.integers(len(mobs))]; load = loads[rng.integers(len(loads))]
        sc = scens[rng.integers(len(scens))]; run = a.runBase + ep
        ue.ns3Settings.update({'mobility': mob, 'cbrRate': load, 'RngRun': run})
        ue.ns3Settings.update(BASE)
        if a.randomize > 0 and rng.random() < a.randomize:
            sc, net_cfg = random_network(rng, speeds)
            ue.ns3Settings.update(net_cfg)
            print('episode %d random network %s: %s' % (ep, sc, net_cfg), flush=True)
        else:
            ue.ns3Settings.update(SCENARIOS[sc])
        ue.ns3Settings.update(extra)
        t0 = time.time()
        obs, _ = env.reset()
        pending = {}  # source id -> (features of the chosen gateway, chosen slot, current gateway slot)
        n = 0; rsum = 0.0; nsw = 0; losses = []
        done = False
        while not done:
            agent, mask, F = parse(obs)
            # the reward arriving now belongs to this source's previous decision
            if agent in pending and n > 0:
                fprev = pending.pop(agent)
                bS[pbuf], bR[pbuf], bS2[pbuf], bM2[pbuf] = fprev, last_r, F, mask
                pbuf = (pbuf + 1) % B; nbuf = min(nbuf + 1, B)
                rsum += last_r
            if mask.any():
                norm.update(F[mask])
                if step == a.warmup:
                    norm.frozen = True
                eps = max(a.epsEnd, a.epsStart - (a.epsStart - a.epsEnd) * step / a.epsSteps)
                valid = np.flatnonzero(mask)
                if step < a.warmup or rng.random() < eps:
                    act = int(rng.choice(valid))
                else:
                    q, _ = net.forward(norm(F[valid]))
                    act = int(valid[int(np.argmax(q[:, 0]))])
                cur = np.flatnonzero(mask & (F[:, 8] > 0.5))
                nsw += int(len(cur) > 0 and cur[0] != act)
                pending[agent] = F[act].copy()
            else:
                act = 0
            obs, reward, term, trunc, _ = env.step(act)
            last_r = float(reward)
            done = term or trunc
            n += 1; step += 1
            if step > a.warmup and nbuf >= a.batch:
                i = rng.integers(nbuf, size=a.batch)
                tgt = bR[i].copy()
                if a.gamma > 0:
                    S2 = norm(bS2[i].reshape(-1, N_FEAT))
                    q2, _ = tnet.forward(S2)
                    q2 = q2[:, 0].reshape(a.batch, MAX_GW)
                    q2 = np.where(bM2[i], q2, -np.inf).max(1)
                    tgt += a.gamma * np.where(np.isfinite(q2), q2, 0.0)
                losses.append(net.train_step(norm(bS[i]), tgt, lr=a.lr))
                if step % a.targetEvery == 0:
                    tnet = net.copy()
            if a.maxSteps and n >= a.maxSteps:
                break
        wall = time.time() - t0
        nd = max(1, n)
        with open(log_path, 'a') as f:
            f.write('%d,%s,%s,%g,%d,%d,%.4f,%.3f,%.3f,%.5f,%.0f\n' % (
                ep, sc, mob, load, run, n, rsum / nd, nsw / nd, eps if n else 0,
                float(np.mean(losses)) if losses else float('nan'), wall))
        save_model(os.path.join(a.out, 'legato-q.txt'), net, norm)
        save_model(os.path.join(a.out, 'legato-q-ep%03d.txt' % ep), net, norm)
        np.savez(state_path + '.tmp.npz', W=np.array(net.W, dtype=object), b=np.array(net.b, dtype=object),
                 nn=norm.n, mu=norm.mu, m2=norm.m2, frozen=norm.frozen, ep=ep + 1, step=step,
                 nbuf=nbuf, bS=bS[:nbuf], bR=bR[:nbuf], bS2=bS2[:nbuf], bM2=bM2[:nbuf])
        os.replace(state_path + '.tmp.npz', state_path)
        print('episode %d %s %s load %g run %d: %d steps, mean reward %.3f, switch share %.3f, %.0f s'
              % (ep, sc, mob, load, run, n, rsum / nd, nsw / nd, wall), flush=True)
    env.close()


if __name__ == '__main__':
    main()
