"""Held-count diagnostic (input 14 fixed at 3)."""
import glob,re,json,numpy as np,pandas as pd
from scipy import stats as st
import os
R=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','data')
E=pd.read_csv(os.path.join(R,'evaluation_runs.csv'),low_memory=False)
rows=[]
x=pd.read_csv(os.path.join(R,'held_count_runs.csv')); x=x.loc[:,~x.columns.duplicated()]; x['sc']=x.setting; x['load']=x.load_pps; x['pol']=x.model+'h'
for c in ('pdr','delayMs','gwSwitches','bhDrops','sent','relayed','received','share0','share1','share2','share3'): x[c]=x[c].astype(float)
G=E[E.part.eq('G')&E.setting.isin(['gw2','gw4'])].copy(); G['sc']=G.setting; G['load']=G.load_pps; G['pol']=G.policy_label
cols=['sc','load','seed','pol','pdr','delayMs','gwSwitches','bhDrops','sent','relayed','received','share0','share1','share2','share3']
A=pd.concat([G[cols],x[cols]],ignore_index=True)
def ci(z): return st.t.ppf(.975,len(z)-1)*z.std(ddof=1)/np.sqrt(len(z))
def cmp(z):
    z=z.dropna(); return dict(n=len(z),diff=z.mean(),ci=ci(z),win=100*(z>0).mean(),p=st.wilcoxon(z,zero_method='pratt').pvalue)
out={}
for sc in ('gw4','gw2'):
    if not (x.sc==sc).any(): continue
    P=A[A.sc==sc].pivot_table(index=['load','seed'],columns='pol',values='pdr')
    for r in 'FR':
        k=[f'{r}{i}' for i in (1,2,3)]; kh=[c+'h' for c in k]
        if not set(kh)<=set(P): continue
        full=P[kh].notna().all(axis=1); Q=P[full]
        tr,he,tu=Q[k].mean(axis=1),Q[kh].mean(axis=1),Q['tuned']
        o=dict(pairs=int(full.sum()),trained=tr.mean(),held=he.mean(),tuned=tu.mean(),held_minus_trained=cmp(he-tr),held_minus_tuned=cmp(he-tu),
               per_model={c:dict(trained=Q[c].mean(),held=Q[c+'h'].mean(),gap_closed=100*(Q[c+'h'].mean()-Q[c].mean())/(tu.mean()-Q[c].mean()),**{'d':cmp(Q[c+'h']-Q[c])}) for c in k})
        D=A[A.sc==sc].pivot_table(index=['load','seed'],columns='pol',values='delayMs')[full]; o['delay']={'trained':D[k].mean(axis=1).mean(),'held':D[kh].mean(axis=1).mean(),'tuned':D.tuned.mean()}
        A2=A[A.sc==sc].assign(man=lambda d:d.sent-d.relayed); D=A2.pivot_table(index=['load','seed'],columns='pol',values='man')[full]; o['manet_loss']={c:D[c].mean() for c in k+kh+['tuned']}
        o['switches']={c:A[(A.sc==sc)&(A.pol==c)].gwSwitches.mean() for c in k+kh+['tuned']}
        out[sc+r]=o
sec=[k for k in ('gw4R','gw2F','gw2R') if k in out]; ps=np.array([out[k]['held_minus_trained']['p'] for k in sec]); od=ps.argsort(); prev=0
for i,j in enumerate(od): prev=max(prev,min(1,ps[j]*(len(ps)-i))); out[sec[j]]['held_minus_trained']['holm']=prev
json.dump(out,open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'held_count.json'),'w'),indent=1,default=float)
def show(o,ind=0):
    for k,v in o.items():
        if isinstance(v,dict): print(' '*ind+k); show(v,ind+2)
        else: print(' '*ind+k, round(v,4) if isinstance(v,float) else v)
show(out)
