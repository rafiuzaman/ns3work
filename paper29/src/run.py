"""Repeat runs of the study and compare them with the stored results.
  python3 run.py check 40      # 40 runs drawn at random from the main study and the extra block
  python3 run.py main          # all 16,920 runs of the main study  (about 15 min on 4 cores)
  python3 run.py extra         # all 5,400 runs of the extra block
Results of 'main' and 'extra' are written to rerun_<name>.csv; the comparison is printed."""
import csv, gzip, os, random, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import settings_extra, settings_main
HERE = os.path.dirname(os.path.abspath(__file__)); EXE = os.path.join(HERE, 'js2')

def build():
    src = os.path.join(HERE, 'joinstorm2.cc')
    if not os.path.exists(EXE) or os.path.getmtime(EXE) < os.path.getmtime(src):
        subprocess.run(['g++', '-O3', '-march=native', '-o', EXE, src], check=True)

def one(job):
    s, seed = job
    out = subprocess.run([EXE, f'seed={seed}'] + [f'{k}={v}' for k, v in s['args'].items()], capture_output=True, text=True, check=True).stdout
    res = dict(p.split('=') for p in next(l for l in out.splitlines() if l.startswith('RES ')).split()[1:])
    return (s['block'], s['name'], str(seed)), res

def stored(name):
    f = os.path.join(HERE, '..', 'results', name, f'{name}_runs.csv.gz')
    return {(r['block'], r['name'], r['seed']): r for r in csv.DictReader(gzip.open(f, 'rt'))}

def jobs(name):
    if name == 'main':
        return [(s, x) for s in settings_main.S for x in settings_main.seeds(s['block'])]
    return [(s, x) for s in settings_extra.S for x in settings_extra.SEEDS]

def compare(J, old, save=None):
    keys = ('t50', 't95', 't100', 'h1', 'h12', 'joined', 'sent', 'heard', 'ans'); bad = 0; rows = []
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        for k, r in ex.map(one, J):
            d = [x for x in keys if abs(float(r[x]) - float(old[k][x])) > 5.1e-4 * max(1, abs(float(r[x])))]
            bad += bool(d); rows.append([*k] + [r[x] for x in keys])
            if d: print('differs:', *k, d)
    if save: csv.writer(open(save, 'w', newline='')).writerows([['block', 'name', 'seed', *keys]] + rows)
    print(f'{len(J)} runs repeated, {bad} differ from the stored results')

if __name__ == '__main__':
    build(); what = sys.argv[1] if len(sys.argv) > 1 else 'check'
    if what == 'check':
        n = int(sys.argv[2]) if len(sys.argv) > 2 else 40; random.seed(1)
        for name in ('main', 'extra'): print(name, end=': '); compare(random.sample(jobs(name), n // 2), stored(name))
    else: compare(jobs(what), stored(what), f'rerun_{what}.csv')
