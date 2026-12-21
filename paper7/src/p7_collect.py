#!/usr/bin/env python3
"""p7_collect.py RUNDIR OUT.csv -- one row per finished run (RESULT line), with id, wall, host."""
import csv, glob, os, sys
rows, cols = [], []
for f in sorted(glob.glob(os.path.join(sys.argv[1], '*.out'))):
    hdr = res = wall = host = None
    for line in open(f, errors='replace'):
        if line.startswith('RESULTHDR,'): hdr = line.strip().split(',')[1:]
        elif line.startswith('RESULT,'): res = line.strip().split(',')[1:]
        elif line.startswith('WALL,'): wall = line.strip().split(',')[2]
        elif line.startswith('HOST,'): host = line.strip().split(',', 1)[1]
    if hdr and res and len(hdr) == len(res):
        d = dict(zip(hdr, res)); d['id'] = os.path.basename(f)[:-4]; d['wall'] = wall or ''; d['host'] = host or ''
        rows.append(d)
        for c in ['id'] + hdr + ['wall', 'host']:
            if c not in cols: cols.append(c)
tmp = sys.argv[2] + '.tmp'
w = csv.DictWriter(open(tmp, 'w', newline=''), fieldnames=cols); w.writeheader(); w.writerows(rows)
os.replace(tmp, sys.argv[2]); print(len(rows), 'rows')
