"""Paired statistics of the DRL-GS paper (Tables 6-11) from data/evaluation_runs.csv. Output: analysis/stats.json"""
import pandas as pd, numpy as np, json
from scipy import stats
import os, sys
HERE=os.path.dirname(os.path.abspath(__file__))
a=pd.read_csv(os.path.join(HERE,'..','data','evaluation_runs.csv'))
a=a.rename(columns={'policy_label':'pol','setting':'sc','mobility_label':'mob','load_pps':'load'})
a['key']=a.sc+'|'+a.mob+'|'+a.load.astype(str)+'|'+a.seed.astype(str)
a['part']=a.part.replace({'M':'E','A':'E'})
S={}
def holm(p):
    p=np.array(p); o=np.argsort(p); m=len(p); adj=np.empty(m); run=0
    for k,i in enumerate(o): run=max(run,(m-k)*p[i]); adj[i]=min(1,run)
    return adj
def piv(sub,metric='pdr'):
    P=sub.pivot_table(index='key',columns='pol',values=metric)
    if {'F1','F2','F3'}<=set(P.columns): P['DRL-GS-F']=P[['F1','F2','F3']].mean(axis=1)
    if {'R1','R2','R3'}<=set(P.columns): P['DRL-GS-R']=P[['R1','R2','R3']].mean(axis=1)
    return P
def paired(P,ref,others):
    rows=[]
    for b in others:
        if b not in P: continue
        z=(P[ref]-P[b]).dropna(); n=len(z)
        ci=stats.t.ppf(0.975,n-1)*z.std(ddof=1)/np.sqrt(n)
        p=stats.wilcoxon(z,zero_method='pratt').pvalue if (z!=0).any() else 1.0
        rows.append(dict(vs=b,n=n,diff=z.mean(),ci=ci,win=(z>0).mean()*100,p=p))
    for r,h in zip(rows,holm([r['p'] for r in rows])): r['holm']=h
    return rows
M=a[(a.part=='E')&~a.pol.str.startswith('abl')]; G=a[a.part=='G']; A=a[(a.part=='E')&(a.mob=='rwp')]; Sx=a[a.part=='S']
base=['minhop','wlb','modwlb','tuned','fbwlb','ucb']
# main means
cols=['pdr','delayMs','gwSwitches','bhDrops','jainGw','jainSrc']
mm={}
for m in cols:
    P=piv(M,m); mm[m]={k:float(P[k].mean()) for k in P.columns}
    mm[m+'_sd']={k:float(P[k].std()) for k in P.columns}
S['main_means']=mm
P=piv(M)
S['main_pairs']={ref:paired(P,ref,base+(['DRL-GS-F'] if ref=='DRL-GS-R' else [])) for ref in ['DRL-GS-F','DRL-GS-R']}
S['main_models']={k:paired(P,k,['tuned','fbwlb','minhop']) for k in ['F1','F2','F3','R1','R2','R3']}
Pd=piv(M,'delayMs')
S['main_delay_pairs']={ref:paired(Pd,ref,['tuned','fbwlb','minhop']) for ref in ['DRL-GS-F','DRL-GS-R']}
# per scenario, mobility, load
for dim in ['sc','mob','load']:
    out={}
    for v,sub in M.groupby(dim):
        P=piv(sub); out[str(v)]={'means':{k:float(P[k].mean()) for k in P.columns},
            'F':paired(P,'DRL-GS-F',['tuned','fbwlb','minhop']),'R':paired(P,'DRL-GS-R',['tuned','fbwlb','minhop'])}
        Pd=piv(sub,'delayMs'); out[str(v)]['delay']={k:float(Pd[k].mean()) for k in Pd.columns}
    S['by_'+dim]=out
# unseen
out={}
for v,sub in G.groupby('sc'):
    P=piv(sub); out[v]={'means':{k:float(P[k].mean()) for k in P.columns},
       'F':paired(P,'DRL-GS-F',['tuned','fbwlb','minhop','modwlb','ucb']),'R':paired(P,'DRL-GS-R',['tuned','fbwlb','minhop','modwlb','ucb'])}
P=piv(G); out['pooled']={'means':{k:float(P[k].mean()) for k in P.columns},'F':paired(P,'DRL-GS-F',['tuned','fbwlb','minhop','modwlb','ucb']),'R':paired(P,'DRL-GS-R',['tuned','fbwlb','minhop','modwlb','ucb','DRL-GS-F'])}
gw4=G[G.sc=='gw4']; out['gw4_share']={p:[float(gw4[gw4.pol==p]['share%d'%i].mean()) for i in range(4)] for p in ['F1','R1','tuned','minhop']}
out['gw4_bhdrops']={p:float(gw4[gw4.pol==p].bhDrops.mean()) for p in gw4.pol.unique()}
S['unseen']=out
# ablations (RWP rows only, F1 model)
PA=A.pivot_table(index='key',columns='pol',values='pdr')
S['ablation']={'means':{k:float(PA[k].mean()) for k in ['F1','abl_nofb','abl_nobh','abl_nosw','abl_local','tuned','fbwlb']},
  'pairs':paired(PA,'F1',['abl_nofb','abl_nobh','abl_nosw','abl_local']),
  'switch':{k:float(A[A.pol==k].gwSwitches.mean()) for k in ['F1','abl_nofb','abl_nobh','abl_nosw','abl_local']},
  'delay':{k:float(A[A.pol==k].delayMs.mean()) for k in ['F1','abl_nofb','abl_nobh','abl_nosw','abl_local']}}
# decision interval
out={}
for v,sub in Sx.groupby('sc'):
    sub=sub.copy(); sub['pol']=sub.pol.replace({'F1':'F1'})
    Pp=sub.pivot_table(index='key',columns='pol',values='pdr')
    out[v]={'means':{k:float(Pp[k].mean()) for k in Pp.columns},'pairs':paired(Pp,'F1',[c for c in Pp.columns if c!='F1' and c!='R1'])}
# 2 s reference from main: het/shift rwp load 4 for same seeds
for sc in ['het','shift']:
    sub=M[(M.sc==sc)&(M.mob=='rwp')&(M.load==4)]
    out[sc+'-d2']={'means':{k:float(sub[sub.pol==k].pdr.mean()) for k in ['F1','tuned','fbwlb','ucb','R1']}}
S['interval']=out
# overhead
F=M[M.pol.isin(['F1','F2','F3','R1','R2','R3','fbwlb','tuned'])]
S['overhead']={p:{'fbSent':float(F[F.pol==p].fbSent.mean()),'fbRelayed':float(F[F.pol==p].fbRelayed.mean()),'gwCtrl':float(F[F.pol==p].gwCtrl.mean()),'sent':float(F[F.pol==p].sent.mean()),'received':float(F[F.pol==p].received.mean())} for p in ['F1','R1','fbwlb','tuned']}
inf=a[a.pol.isin(['F1','F2','F3','R1','R2','R3'])].infUs
S['infUs']={'median':float(inf.median()),'q1':float(inf.quantile(.25)),'q3':float(inf.quantile(.75))}
S['counts']={'total':int(len(a)),'main_per_pol':int((M.pol=='tuned').sum()),'G_per_pol':int((G.pol=='tuned').sum()),'abl_per':int((a.pol=='abl_nofb').sum()),'S':int(len(Sx))}
json.dump(S,open(os.path.join(HERE,'stats.json'),'w'),indent=1,default=float)
print(json.dumps(S['main_pairs'],indent=0,default=float)[:3000])
print(S['counts'], S['infUs'])
