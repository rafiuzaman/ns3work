#!/usr/bin/env python3
"""compare.py NEWDIR STOREDDIR -- compares the RESULT line of every run in NEWDIR with the stored run of the same id.
The simulated results must be identical; the wall time (WALL) and the decision time (DECISION) depend on the machine."""
import glob, os, sys
line = lambda f: next(l.strip() for l in open(f) if l.startswith('RESULT,'))
same = other = 0
for f in sorted(glob.glob(sys.argv[1] + '/*.out')):
    g = os.path.join(sys.argv[2], os.path.basename(f))
    if not os.path.exists(g): print('no stored run', os.path.basename(f)); continue
    if line(f) == line(g): same += 1
    else: other += 1; print('DIFFERENT', os.path.basename(f), line(f), line(g), sep='\n  ')
print(f'identical {same}, different {other}')
sys.exit(1 if other else 0)
