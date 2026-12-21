#!/usr/bin/env python3
"""p7_dqn_agent2.py -- Paper 7 (16 Dec 2026: = p7_dqn_agent.py plus --bin, see below): train the learned server-selection policy (ALAS-DQN) through the ns3-ai Gym interface.
numpy only (as in the authors' earlier ns3-ai work on the same VM).

One policy is shared by all vehicles. Each Gym step is one task decision. The observation (vec2-iim.cc, policy gym)
holds the vehicle, the id the task will get, up to MAX_RES (task id, reward) pairs resolved since the previous step,
and, for each of G_SLOTS server slots, a valid flag and N_FEAT features of that server as the vehicle knows it.
The agent scores every valid server with the same network (N_FEAT -> h -> h -> 1, tanh) and takes the best one
(epsilon-greedy while training). The reward of a decision (1 = result back within the deadline, else 0) is known
only at creation + deadline; it arrives in a later observation and is paired with the stored features by task id.
The objective of a decision does not depend on later decisions of the same vehicle, so the target is the reward
itself (gamma = 0, a contextual bandit); the network then estimates the probability of an on-time result, the same
quantity that ALAS computes from its model.

Episodes draw the scenario from the tuning set used for every other policy (grid map, 100 vehicles, trace seeds
101-103, capacity mix eq or het, rho 0.6 or 0.9), with simulation runs 5001+ (disjoint from the reporting seeds
11-20 and the pilot seeds 201-210). After every episode the weights are written in the text format of the C++ Mlp
class (policy dqn) and the full state is saved for --resume.

--bin (16 Dec): ns3-ai starts each episode with "./ns3 run <target>", and on VM 24 that command began rebuilding the
whole ns-3 tree (the smoke test of 15 Dec timed out twice). With --bin the agent replaces ns3ai_utils.run_single_ns3
by a direct start of the already built program (same return value: the command and the process), so no build runs.

  python p7_dqn_agent2.py --ns3 ~/ns-allinone-3.48/ns-3.48 --traces DIR --out DIR --episodes 100
"""
import argparse, os, sys, time
import numpy as np

N_FEAT, G_SLOTS, MAX_RES = 10, 4, 16
OBS_LEN = 3 + 2 * MAX_RES + G_SLOTS * (1 + N_FEAT)
FEAT_NAMES = ['hops', 'backlog', 'advAge', 'rho', 'capK', 'ownWorkS', 'serviceS', 'isLast', 'pDeliver', 'nValid']


class QNet:
    def __init__(self, sizes, rng):
        self.sizes = sizes
        self.W, self.b = [], []
        for i in range(len(sizes) - 1):
            lim = np.sqrt(6.0 / (sizes[i] + sizes[i + 1]))
            self.W.append(rng.uniform(-lim, lim, (sizes[i + 1], sizes[i])))
            self.b.append(np.zeros(sizes[i + 1]))
        self.reset_opt()

    def reset_opt(self):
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


class Normaliser:
    """Running mean and SD of the features; frozen after the warm-up so that the exported model is fixed."""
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
    veh, task, k = int(round(x[0])), int(round(x[1])), int(round(x[2]))
    res = x[3:3 + 2 * MAX_RES].reshape(MAX_RES, 2)[:max(0, min(k, MAX_RES))]
    blocks = x[3 + 2 * MAX_RES:].reshape(G_SLOTS, 1 + N_FEAT)
    return veh, task, [(int(round(t)), float(r)) for t, r in res], blocks[:, 0] > 0.5, blocks[:, 1:].copy()


def save_model(path, net, norm):
    with open(path + '.tmp', 'w') as f:
        f.write(' '.join(str(s) for s in net.sizes) + '\n')
        for W, b in zip(net.W, net.b):
            f.write(' '.join('%.9g' % v for v in W.ravel()) + '\n')
            f.write(' '.join('%.9g' % v for v in b) + '\n')
        f.write(' '.join('%.9g' % v for v in norm.mu) + '\n')
        f.write(' '.join('%.9g' % v for v in norm.sd) + '\n')
    os.replace(path + '.tmp', path)


def patch_run(binpath):
    """Replace ns3ai_utils.run_single_ns3 (which runs './ns3 run', and so may build) by a direct start of binpath."""
    import inspect, subprocess
    import ns3ai_utils
    orig = getattr(ns3ai_utils, 'run_single_ns3', None)
    if orig is None:
        print('patch_run: ns3ai_utils.run_single_ns3 not found; not patched', flush=True)
        return
    src = inspect.getsource(orig)
    if 'return cmd, proc' not in src.replace('return (cmd, proc)', 'return cmd, proc'):
        print('patch_run: unexpected run_single_ns3; not patched:\n' + src, flush=True)
        return

    def run_direct(path, pname, setting=None, env=None, show_output=False, **_ignored):  # e.g. debug=False (ns3-ai 2025+)
        e = dict(os.environ)
        if env:
            e.update(env)
        lib = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(binpath))), 'build', 'lib')
        e['LD_LIBRARY_PATH'] = lib + (':' + e['LD_LIBRARY_PATH'] if e.get('LD_LIBRARY_PATH') else '')
        args = [binpath] + ['--%s=%s' % (k, v) for k, v in (setting or {}).items()]
        out = None if show_output else subprocess.DEVNULL
        proc = subprocess.Popen(args, text=True, env=e, stdin=subprocess.PIPE, stdout=out, stderr=out,
                                preexec_fn=os.setpgrp)
        return ' '.join(args), proc

    for m in list(sys.modules.values()):
        if getattr(m, 'run_single_ns3', None) is orig:
            setattr(m, 'run_single_ns3', run_direct)
    print('patch_run: episodes start %s directly' % binpath, flush=True)


def nveh(path):
    import re
    ids = set()
    with open(path, errors='replace') as f:
        for line in f:
            ids.update(re.findall(r'node_\((\d+)\)', line))
    return len(ids)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ns3', required=True)
    ap.add_argument('--target', default='vec2-iim')
    ap.add_argument('--traces', required=True, help='folder with grid-n100-s101.tcl ...')
    ap.add_argument('--out', required=True)
    ap.add_argument('--episodes', type=int, default=100)
    ap.add_argument('--simTime', type=float, default=200)
    ap.add_argument('--hidden', type=int, default=32)
    ap.add_argument('--lr', type=float, default=1e-3)
    ap.add_argument('--batch', type=int, default=64)
    ap.add_argument('--buffer', type=int, default=100000)
    ap.add_argument('--warmup', type=int, default=1000)
    ap.add_argument('--epsStart', type=float, default=1.0)
    ap.add_argument('--epsEnd', type=float, default=0.05)
    ap.add_argument('--epsSteps', type=int, default=40000)
    ap.add_argument('--seeds', default='101,102,103')
    ap.add_argument('--mixes', default='eq,het')
    ap.add_argument('--rhos', default='0.6,0.9')
    ap.add_argument('--theta', default='0.6')
    ap.add_argument('--tMin', default='1')
    ap.add_argument('--runBase', type=int, default=5001)
    ap.add_argument('--seed', type=int, default=7)
    ap.add_argument('--resume', action='store_true')
    ap.add_argument('--bin', default='', help='start this built ns-3 program directly instead of "./ns3 run"')
    a = ap.parse_args()

    import gymnasium as gym
    import types
    try:
        import ray.rllib.env.multi_agent_env  # noqa: F401
    except ImportError:  # ns3ai_gym_env imports ray for its multi-agent class, which is not needed here
        for name in ('ray', 'ray.rllib', 'ray.rllib.env', 'ray.rllib.env.multi_agent_env'):
            sys.modules.setdefault(name, types.ModuleType(name))
        sys.modules['ray.rllib.env.multi_agent_env'].MultiAgentEnv = object
    import ns3ai_gym_env  # noqa: F401
    if a.bin:
        patch_run(os.path.abspath(os.path.expanduser(a.bin)))

    a.out = os.path.abspath(os.path.expanduser(a.out))  # ns3ai_utils changes directory to the ns-3 tree
    a.traces = os.path.abspath(os.path.expanduser(a.traces))
    os.makedirs(a.out, exist_ok=True)
    rng = np.random.default_rng(a.seed)
    net = QNet([N_FEAT, a.hidden, a.hidden, 1], rng)
    norm = Normaliser()
    state_path = os.path.join(a.out, 'state.npz')
    log_path = os.path.join(a.out, 'train-log.csv')
    ep0, step = 0, 0
    B = a.buffer
    bS = np.zeros((B, N_FEAT)); bR = np.zeros(B)
    nbuf = pbuf = 0
    if a.resume and os.path.exists(state_path):
        s = np.load(state_path, allow_pickle=True)
        net.W = list(s['W']); net.b = list(s['b']); net.reset_opt()
        norm.n, norm.mu, norm.m2, norm.frozen = int(s['nn']), s['mu'], s['m2'], bool(s['frozen'])
        ep0, step = int(s['ep']), int(s['step'])
        rng = np.random.default_rng(a.seed + 1000 * ep0)
        k = int(s['nbuf']); bS[:k], bR[:k] = s['bS'], s['bR']
        nbuf, pbuf = k, k % B
        print('resumed at episode', ep0, 'step', step, flush=True)
    if not os.path.exists(log_path):
        open(log_path, 'w').write('ep,traceSeed,mix,rho,run,steps,resolved,onTimeShare,eps,loss,wall\n')

    seeds = [int(x) for x in a.seeds.split(',')]
    mixes = a.mixes.split(','); rhos = [float(x) for x in a.rhos.split(',')]
    caps = {'eq': '1,1,1,1', 'het': '1,1,2,4'}
    nv = {sd: nveh(os.path.join(a.traces, 'grid-n100-s%d.tcl' % sd)) for sd in seeds}
    # srvPos is left out: the default places the 4 RSUs at (250,250), (750,250), (250,750), (750,750) on a 1000 m
    # area, the same as the grid runs of the main study (a ';' in the argument could break the ns3 command line)
    base = {'policy': 'gym', 'mobility': 'ns2', 'areaX': 1000, 'areaY': 1000, 'label': 'grid', 'workMean': 2000,
            'deadline': 3, 'simTime': a.simTime, 'nParts': 1, 'partSize': 1400, 'advTtl': 4, 'channel': 'nakagami',
            'advInterval': 2, 'theta': a.theta, 'tMin': a.tMin}
    env = None
    for ep in range(ep0, a.episodes):
        sd = seeds[rng.integers(len(seeds))]; mix = mixes[rng.integers(len(mixes))]
        rho = rhos[rng.integers(len(rhos))]; run = a.runBase + ep
        settings = dict(base, trace=os.path.join(a.traces, 'grid-n100-s%d.tcl' % sd), numVeh=nv[sd],
                        capMix=caps[mix], rho=rho, RngRun=run)
        if env is None:
            env = gym.make('ns3ai_gym_env/Ns3-v0', targetName=a.target, ns3Path=a.ns3, ns3Settings=settings)
        else:
            env.unwrapped.ns3Settings.clear()
            env.unwrapped.ns3Settings.update(settings)
        t0 = time.time()
        obs, _ = env.reset()
        pending = {}  # task id -> features of the chosen server
        n = nres = non = 0; losses = []; eps = 1.0
        done = False
        while not done:
            veh, task, res, mask, F = parse(obs)
            for tid, r in res:
                f = pending.pop(tid, None)
                if f is None:
                    continue
                bS[pbuf], bR[pbuf] = f, r
                pbuf = (pbuf + 1) % B; nbuf = min(nbuf + 1, B)
                nres += 1; non += r > 0.5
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
                pending[task] = F[act].copy()
            else:
                act = 0
            obs, reward, term, trunc, _ = env.step(act)
            done = term or trunc
            n += 1; step += 1
            if step > a.warmup and nbuf >= a.batch:
                i = rng.integers(nbuf, size=a.batch)
                losses.append(net.train_step(norm(bS[i]), bR[i], lr=a.lr))
        wall = time.time() - t0
        with open(log_path, 'a') as f:
            f.write('%d,%d,%s,%g,%d,%d,%d,%.4f,%.3f,%.5f,%.0f\n' % (
                ep, sd, mix, rho, run, n, nres, non / max(1, nres), eps,
                float(np.mean(losses)) if losses else float('nan'), wall))
        save_model(os.path.join(a.out, 'dqn-q.txt'), net, norm)
        save_model(os.path.join(a.out, 'dqn-q-ep%03d.txt' % ep), net, norm)
        np.savez(state_path + '.tmp.npz', W=np.array(net.W, dtype=object), b=np.array(net.b, dtype=object),
                 nn=norm.n, mu=norm.mu, m2=norm.m2, frozen=norm.frozen, ep=ep + 1, step=step,
                 nbuf=nbuf, bS=bS[:nbuf], bR=bR[:nbuf])
        os.replace(state_path + '.tmp.npz', state_path)
        print('episode %d seed %d %s rho %g run %d: %d steps, %d resolved, on-time share %.3f, eps %.3f, %.0f s'
              % (ep, sd, mix, rho, run, n, nres, non / max(1, nres), eps, wall), flush=True)
    if env is not None:
        env.close()


if __name__ == '__main__':
    main()
