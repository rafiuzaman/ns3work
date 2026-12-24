"""a_moving.py D RUNDIR... (D = 2d or 3d) -- moving relays, evaluation traces (seeds 911-920). Families F1/F2 (each policy minus fixed, per K and shift time, 6 tests, Holm on Wilcoxon-Pratt),
F3 (K=2 fixed minus K=1 best mover), F4 (never shifting). Unit = trace, n = 10. Written before any
evaluation run was opened."""
import sys,glob,numpy as np
from scipy import stats
D=sys.argv[1]; V={}
for r in sys.argv[2:]:
    for f in glob.glob(r+'/*.out'):
        s,dp,*k=f.split('/')[-1][:-4].split('-'); d,p=dp.split('.')
        if d!=D: continue
        R=u=H=None
        for l in open(f):
            q=l.strip().split(',')
            if q[0]=='RESULTHDR':H=q[1:]
            if q[0]=='RESULT':R=dict(zip(H,q[1:]))
            if q[0]=='UAVRES':u=dict(zip(q[1::2],q[2::2]))
        x={**R,**{'u_'+a:b for a,b in u.items()}}
        key=(p,'-'.join(k))
        if s in V.get(key,{}): assert V[key][s]['onTime']==x['onTime'] and V[key][s]['generated']==x['generated'],('two machines differ',f)
        V.setdefault(key,{})[s]=x
S=[str(i) for i in range(911,921)]
P=['p600','p300']+(['p0'] if D=='2d' else [])
bad=[(k,len(v)) for k,v in V.items() if len(v)!=10]; print('incomplete',bad)
for p in P:
    for s in S:
        g={V[k][s]['generated'] for k in V if k[0]==p and s in V[k]}
        if len(g)>1: print('TASKS DIFFER',p,s,g)
c=lambda p,k,m='onTimePct': np.array([float(V[p,k][s][m]) for s in S])
def holm(p):
    o=np.argsort(p);r=np.empty(len(p));m=0
    for i,j in enumerate(o): m=max(m,(len(p)-i)*p[j]); r[j]=min(1,m)
    return r
def fam(name,pairs):
    o=[]
    for (a,b) in pairs:
        d=c(*a)-c(*b); h=stats.t.ppf(.975,9)*d.std(ddof=1)/10**.5
        o.append((a,b,d.mean(),h,(d>0).sum(),stats.wilcoxon(d,zero_method='pratt').pvalue if d.any() else 1.))
    print('\n##',name)
    for x,q in zip(o,holm([x[5] for x in o])): print(f"  {x[0][0]} {x[0][1]:10s} - {x[1][1]:9s} {x[2]:+6.2f} ± {x[3]:4.2f}  above0 {x[4]:2d}/10  p {x[5]:.4f}  Holm {q:.4f}")
if __name__=='__main__' and not bad:
    for p in P:
        print(f'\n== {D} {p}: on time %, coverage %, expected delivery, km')
        for k in sorted(k for q,k in V if q==p): print(f"  {k:10s} {c(p,k).mean():6.2f} {100*c(p,k,'u_cov').mean():6.1f} {c(p,k,'u_val').mean():6.3f} {c(p,k,'u_uavKm').mean():6.1f}")
    M=['aura','chase','swarm','tt','oracle','jump']
    for p in P:
        for K in (1,2):
            m=[x for x in M if (p,f'k{K}.{x}') in V]
            fam(f"{'F4' if p=='p0' else 'F1' if D=='2d' else 'F2'} {p} K={K}",[((p,f'k{K}.{x}'),(p,f'k{K}.fixed')) for x in m])
    fam('fixed minus none (descriptive)',[((p,f'k{K}.fixed'),(p,'none')) for p in P for K in (1,2)])
    f3=[]
    for p in P:
        best=max([x for x in M[:4] if (p,f'k1.{x}') in V],key=lambda x:c(p,f'k1.{x}').mean()); f3.append(((p,'k2.fixed'),(p,f'k1.{best}')))
    fam('F3 second fixed UAV minus best mover with one UAV',f3)
