"""a_tuning.py -- choice of the settings on the tuning traces 901-903 (one UAV, 600 and 300 s)."""
import os,glob,collections,sys,numpy as np
W=os.path.dirname(os.path.abspath(__file__))+'/../work/runs/'
V=collections.defaultdict(dict); E={}
def rd(f):
    R=u=None
    for l in open(f):
        q=l.strip().split(',')
        if q[0]=='RESULTHDR':H=q[1:]
        if q[0]=='RESULT':R=dict(zip(H,q[1:]))
        if q[0]=='UAVRES':u=dict(zip(q[1::2],q[2::2]))
    return R,u
for f in glob.glob(W+'tune2/*.out')+glob.glob(W+'tune3/*.out'):
    n=f.split('/')[-1][:-4]; s,d,*k=n.split('-'); k='-'.join(k); V[k][s,d.split('.')[1]]=rd(f)
T=[(s,p) for p in('p600','p300') for s in('901','902','903')]
# fixed reference: runs of the list shiftpilot (same traces, same draw; fixed 1100:1700)
ref={}
for s,p in T:
    for k in('none','k1.fixed','k1.jump','k1.oracle'): ref[k,s,p]=rd(W+f'shiftpilot/{s}-{p}-{k}.out')
on=lambda r:float(r[0]['onTimePct'])
print('tasks equal:',all(V[k][t][0]['generated']==ref['k1.fixed',*t][0]['generated'] for k in V for t in V[k]))
rows=[]
for k in V:
    c=[t for t in T if t in V[k]]
    g=[on(V[k][t])-on(ref['k1.fixed',*t]) for t in c]
    rows.append((np.mean(g),k,len(c),np.mean([x for x,t in zip(g,c) if t[1]=='p600'] or [np.nan]),np.mean([x for x,t in zip(g,c) if t[1]=='p300'] or [np.nan]),np.mean([float(V[k][t][1]['uavKm']) for t in c])))
print('gain over the fixed plan, points: all / 600 s / 300 s, km flown')
for r in sorted(rows,reverse=True): print(f"{r[1]:18s} n{r[2]}  {r[0]:+5.2f}  {r[3]:+5.2f}  {r[4]:+5.2f}  {r[5]:5.1f} km")
for k in('none','k1.oracle','k1.jump'): print(k,*(f"{np.mean([on(ref[k,*t])-on(ref['k1.fixed',*t]) for t in T if t[1]==p]):+.2f}" for p in('p600','p300')))
