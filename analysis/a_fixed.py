"""a_fixed.py -- fixed relays, steady traffic (list main1). Unit = trace, mean of its two draws, n = 10. Paired differences,
95% t interval, Wilcoxon (Pratt), Holm within a family."""
import os,glob,collections,numpy as np
from scipy import stats
V=collections.defaultdict(dict); G={}; ex={}
for f in glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)),'../work/runs/main1/*.out')):
    n=f.split('/')[-1][:-4]; *a,s,d=n.split('-'); sub,k=a[0],'-'.join(a[1:]); R=H=None;u={}
    for l in open(f):
        q=l.strip().split(',')
        if q[0]=='RESULTHDR':H=q[1:]
        if q[0]=='RESULT':R=dict(zip(H,q[1:]))
        if q[0]=='UAVRES':u=dict(zip(q[1::2],q[2::2]))
    R={**R,**{'u_'+a:b for a,b in u.items()}}
    V[sub,k][s,d]=R
print('cells',len(V))
S=[f's{i}' for i in range(11,21)]
def cell(c,m): return np.array([np.mean([float(V[c][s,d][m]) for d in('d1','d2')]) for s in S])
bad=0
for sub in {c[0] for c in V}:
    for s in S:
        for d in('d1','d2'):
            if len({V[c][s,d]['generated'] for c in V if c[0]==sub})!=1: bad+=1
print('unequal task counts',bad)
def holm(p):
    o=np.argsort(p);r=np.empty(len(p));m=0
    for i,j in enumerate(o): m=max(m,(len(p)-i)*p[j]); r[j]=min(1,m)
    return r
def cmpf(name,pairs,m='onTimePct'):
    out=[]
    for a,b in pairs:
        d=cell(a,m)-cell(b,m); h=stats.t.ppf(.975,9)*d.std(ddof=1)/10**.5
        w=stats.wilcoxon(d,zero_method='pratt').pvalue if d.any() else 1
        out.append((a,b,d.mean(),h,stats.ttest_1samp(d,0).pvalue,w,(d>0).sum()))
    ph=holm([o[5] for o in out]); pt=holm([o[4] for o in out]); print('\n##',name,m)
    for o,x,y in zip(out,ph,pt): print(f"{o[0][0]+'/'+o[0][1]:22s} - {o[1][1]:14s} {o[2]:+6.2f} ± {o[3]:.2f}  wins {o[6]}/10  W {o[5]:.4f} holm {x:.3f} | t holm {y:.4f}")
if __name__=='__main__':
    M=['onTimePct']+[m for m in H if m in('completedPct','lostPct','e2eMean','p95','hops','ctrlPerNode')]+['u_cov','u_val']
    print(H)
    for c in sorted(V): print(f"{c[0]+'/'+c[1]:24s}"+' '.join(f"{m}={cell(c,m).mean():7.2f}" for m in M))
    k=lambda i:('base','none') if i==0 else ('base',f'k{i}.cover')
    print(sorted(V))
    cmpf('K vs none',[(k(i),k(0)) for i in range(1,6)])
    cmpf('K step',[(k(i),k(i-1)) for i in range(1,6)])
    cmpf('plan',[(('base','k3.cover'),c) for c in sorted(V) if c[0]=='base' and c[1].startswith('k3') and c[1]!='k3.cover'])
    subs=sorted({c[0] for c in V}-{'base'})
    cmpf('subsets K3-none',[((s,[c[1] for c in V if c[0]==s and c[1]!='none'][0]),(s,'none')) for s in subs if (s,'none') in V])
