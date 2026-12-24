"""paper_tables.py -- the result tables of the paper (Tables 4 to 8, A.1 and A.2), made from ../work/runs (run tools/unpack.sh first).
Shares in %, differences in percentage points. `python3 paper_tables.py` prints them; the stored output is ../results/out_paper_tables.txt."""
import sys,io,contextlib,numpy as np
from scipy import stats
from paper_data import C,bb
t9=stats.t.ppf(.975,9)
f=lambda x,n=1,s=False:(f'{x:+.{n}f}' if s and round(x,n)!=0 else f'{abs(x) if round(x,n)==0 else x:.{n}f}').replace('-','−')
def d(z): return z.mean(),t9*z.std(ddof=1)/10**.5
def w(z): return stats.wilcoxon(z,zero_method='pratt',method='exact' if len(set(np.abs(z)))==len(z) and np.all(z!=0) else 'auto').pvalue if z.any() else 1.
def holm(p):
    o=np.argsort(p);r=np.empty(len(p));m=0
    for i,j in enumerate(o): m=max(m,(len(p)-i)*p[j]); r[j]=min(1,m)
    return r
pf=lambda p:'<0.001' if p<.0005 else f'{p:.3f}'
T={}
# fixed relays
k=lambda i:('base','none') if i==0 else ('base',f'k{i}.cover'); L=[]
g=lambda i,m:bb.cell(k(i),m)
st=holm([w(g(i,'onTimePct')-g(i-1,'onTimePct')) for i in range(1,6)])
L=['Table: On-time tasks with zero to five fixed UAVs at the planned hover points (Hyderabad, 60 vehicles, three RSUs). Means of ten traces; ± gives the half-width of the 95% confidence interval.\n','| UAVs | Tasks on time (%) | Gain over no UAV (points) | Gain over one UAV fewer (points) | Vehicles covered (%) | Expected delivery | No server known (%) | Lost on the way up (%) |','|---|---|---|---|---|---|---|---|']
for i in range(6):
    a,h=d(g(i,'onTimePct')-g(0,'onTimePct')); b,q=d(g(i,'onTimePct')-g(max(i-1,0),'onTimePct')); gen=g(i,'generated')
    L.append(f"| {i} | {f(g(i,'onTimePct').mean())} | "+('–' if i==0 else f'{f(a,1,1)} ± {f(h)}')+' | '+('–' if i==0 else f'{f(b,1,1)} ± {f(q)}'+('*' if st[i-1]<.05 else ''))+f" | {f(100*g(i,'u_cov').mean())} | {f(g(i,'u_val').mean(),2)} | {f((100*g(i,'noServer')/gen).mean())} | {f((100*g(i,'lostUpload')/gen).mean())} |")
T['fixed']='\n'.join(L)+'\n\n@@NOTE\\* Holm-adjusted p < 0.05 in the test against one UAV fewer.\n'
# main setting
N=[('none','No UAV'),('k1.fixed','Fixed plan'),('k1.tt','Timetable'),('k1.chase','Chase'),('k1.aura','Cost-aware chase'),('k1.cchase','Coverage chase†'),('k1.swarm','Coverage swarm'),('k1.oracle','True positions (reference)'),('k1.jump','No flight time (reference)')]
c=C['2d']; L=['Table: One UAV and two districts, with a shift of the demand after 600 s. Means of ten traces of 1,200 s.\n','| Policy | Tasks on time (%) | Gain over the fixed plan (points) | Vehicles covered (%) | Expected delivery | Distance flown (km) |','|---|---|---|---|---|---|']
M=[x for x,_ in N if x in('k1.tt','k1.chase','k1.aura','k1.swarm','k1.oracle','k1.jump')]; H=dict(zip(M,holm([w(c('p600',x)-c('p600','k1.fixed')) for x in M])))
for x,n in N:
    a,h=d(c('p600',x)-c('p600','k1.fixed')); L.append(f"| {n} | {f(c('p600',x).mean())} | "+('–' if x=='k1.fixed' else f'{f(a,1,1)} ± {f(h)}'+('*' if H.get(x,1)<.05 else ''))+f" | {f(100*c('p600',x,'u_cov').mean())} | {f(c('p600',x,'u_val').mean(),2)} | "+('–' if x=='none' else f(c('p600',x,'u_uavKm').mean()))+' |')
T['main']='\n'.join(L)+'\n\n@@NOTE\\* Holm-adjusted p < 0.05 in the family of six tests. † Added later (Section 4.3), outside the family.\n'
# goal
S=[('2d','p600','Two, 600 s'),('2d','p300','Two, 300 s'),('2d','p0','Two, no shift'),('3d','p600','Three, 600 s'),('3d','p300','Three, 300 s')]
L=['Table: Coverage chase against chase, which differ only in the goal of the plan, and against the fixed plan. Differences in on-time tasks in percentage points with 95% confidence intervals (ten traces).\n','| Districts, shift | UAVs | On time (%) | Minus chase | p | Minus fixed plan | p |','|---|---|---|---|---|---|---|']
for D,p,n in S:
    for K in(1,2):
        a=C[D](p,f'k{K}.cchase'); r=[]
        for b in('chase','fixed'): z=a-C[D](p,f'k{K}.{b}'); m,h=d(z); r.append((f'{f(m,1,1)} ({f(m-h,1,1)} to {f(m+h,1,1)})',pf(w(z))))
        L.append(f'| {n} | {K} | {f(a.mean())} | {r[0][0]} | {r[0][1]} | {r[1][0]} | {r[1][1]} |')
T['goal']='\n'.join(L)+'\n\n@@NOTEWilcoxon signed-rank test, not corrected. Runs added later (Section 4.3).\n'
# wrong times
L=['Table: Timetable whose departures are 60 to 120 s early or late at random. Differences in on-time tasks in percentage points with 95% confidence intervals (ten traces).\n','| Districts, shift | UAVs | Minus fixed plan | p | Minus exact timetable | p |','|---|---|---|---|---|---|']
for D,p,n in S:
    if p=='p0': continue
    for K in(1,2):
        a=C[D](p,f'k{K}.tterr'); r=''
        for b in('fixed','tt'): z=a-C[D](p,f'k{K}.{b}'); m,h=d(z); r+=f' {f(m,1,1)} ({f(m-h,1,1)} to {f(m+h,1,1)}) | {pf(w(z))} |'
        L.append(f'| {n} | {K} |{r}')
T['wrong']='\n'.join(L)+'\n\n@@NOTEWilcoxon signed-rank test, not corrected. Runs added later (Section 4.3).\n'
# second UAV against movement
NM={'tt':'timetable','chase':'chase','aura':'cost-aware chase','swarm':'coverage swarm'}; L=['Table: A second fixed UAV against the best way of moving a single UAV. Differences in on-time tasks in percentage points with 95% confidence intervals (ten traces).\n','| Districts, shift | Best moving policy, one UAV | On time (%) | Two fixed UAVs (%) | Difference | Adjusted p |','|---|---|---|---|---|---|']
for D in('2d','3d'):
    r=[]
    for DD,p,n in S:
        if DD!=D: continue
        best=max([x for x in NM if not(p=='p0' and x=='tt')],key=lambda x:C[D](p,f'k1.{x}').mean()); z=C[D](p,'k2.fixed')-C[D](p,f'k1.{best}'); m,h=d(z); r.append([f'| {n} | {NM[best].capitalize()} | {f(C[D](p,"k1."+best).mean())} | {f(C[D](p,"k2.fixed").mean())} | {f(m,1,1)} ({f(m-h,1,1)} to {f(m+h,1,1)})',w(z)])
    for (a,_),q in zip(r,holm([x[1] for x in r])): L.append(f'{a} | {pf(q)} |')
T['second']='\n'.join(L)+'\n'
# appendix
A=[('tt','Timetable'),('chase','Chase'),('aura','Cost-aware chase'),('swarm','Coverage swarm'),('oracle','True positions'),('jump','No flight time')]
L=['Table: Policy minus fixed plan with the same number of UAVs, for all families of tests: difference in on-time tasks in percentage points ± half-width of the 95% confidence interval, and Holm-adjusted p in parentheses.\n','| Policy | '+' | '.join(f'{n}, {K} UAV'+('s' if K==2 else '') for K in(1,2) for D,p,n in S[:3])+' |','|---|'+'---|'*6]
def block(Sx):
    out={x:[] for x,_ in A}
    for K in(1,2):
        for D,p,n in Sx:
            M=[x for x,_ in A if not(p=='p0' and x=='tt')]; z={x:C[D](p,f'k{K}.{x}')-C[D](p,f'k{K}.fixed') for x in M}; q=dict(zip(M,holm([w(z[x]) for x in M])))
            for x,_ in A: out[x].append('–' if x not in z else f'{f(d(z[x])[0],1,1)} ± {f(d(z[x])[1])} ({pf(q[x])})')
    return out
o=block(S[:3]); L+=[f'| {n} | '+' | '.join(o[x])+' |' for x,n in A]
T['app1']='\n'.join(L)+'\n'
L=['Table: As Table A.1, with three districts.\n','| Policy | '+' | '.join(f'{n}, {K} UAV'+('s' if K==2 else '') for K in(1,2) for D,p,n in S[3:])+' |','|---|'+'---|'*4]; o=block(S[3:]); L+=[f'| {n} | '+' | '.join(o[x])+' |' for x,n in A]; T['app2']='\n'.join(L)+'\n'

if __name__=='__main__':
    for v in T.values(): print(v.replace('@@NOTE','Note. '))
