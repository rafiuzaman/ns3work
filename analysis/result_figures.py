"""Figures 4-7 of the DRL-GS paper from the data folder."""
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
import pandas as pd, numpy as np
from scipy import stats
plt.rcParams.update({'font.family':['Arial','Liberation Sans','DejaVu Sans'],'font.size':8,'axes.linewidth':0.6,'xtick.major.width':0.6,'ytick.major.width':0.6,
  'axes.spines.top':False,'axes.spines.right':False,'legend.frameon':False,'pdf.fonttype':42,'ps.fonttype':42,'savefig.dpi':600})
import os
HERE=os.path.dirname(os.path.abspath(__file__)); OUT=os.path.join(HERE,'figs')+'/'; os.makedirs(OUT,exist_ok=True)
a=pd.read_csv(os.path.join(HERE,'..','data','evaluation_runs.csv'))
a=a.rename(columns={'policy_label':'pol','setting':'sc','mobility_label':'mob','load_pps':'load'})
a['key']=a.sc+'|'+a.mob+'|'+a.load.astype(str)+'|'+a.seed.astype(str)
a['part']=a.part.replace({'M':'E','A':'E'})
M=a[(a.part=='E')&~a.pol.str.startswith('abl')]; G=a[a.part=='G']
COL={'minhop':'#9e9e9e','modwlb':'#c7a76c','tuned':'#4d4d4d','fbwlb':'#4c9a5b','DRL-GS-F':'#2f6db5','DRL-GS-R':'#d1573b','wlb':'#d9c9a3','ucb':'#a58cc4'}
LAB={'minhop':'Min-hop','modwlb':'Mod-WLB','tuned':'Tuned WLB','fbwlb':'FB-WLB','DRL-GS-F':'DRL-GS-F','DRL-GS-R':'DRL-GS-R','wlb':'WLB','ucb':'D-UCB'}
def withmeans(df,metric):
    P=df.pivot_table(index='key',columns='pol',values=metric)
    P['DRL-GS-F']=P[['F1','F2','F3']].mean(axis=1); P['DRL-GS-R']=P[['R1','R2','R3']].mean(axis=1); return P
def ci(x):
    x=np.asarray(x); n=len(x); return stats.t.ppf(.975,n-1)*x.std(ddof=1)/np.sqrt(n)
def save(fig,name):
    for ext in ['png','tif','eps','pdf']:
        kw={'dpi':600} if ext in('png','tif') else {}
        if ext=='tif': kw['pil_kwargs']={'compression':'tiff_lzw'}
        fig.savefig(OUT+name+'.'+ext,bbox_inches='tight',**kw)
    plt.close(fig)
POLS=['minhop','modwlb','tuned','fbwlb','DRL-GS-F','DRL-GS-R']
# Fig 5: PDR and delay by scenario
fig,ax=plt.subplots(1,2,figsize=(6.85,2.5))
scs=['equal','het','lossy','shift']; w=0.13
for j,(metric,yl) in enumerate([('pdr','Packet delivery ratio (%)'),('delayMs','Mean end-to-end delay (ms)')]):
    for i,p in enumerate(POLS):
        m=[];e=[]
        for sc in scs:
            P=withmeans(M[M.sc==sc],metric); m.append(P[p].mean()); e.append(ci(P[p]))
        ax[j].bar(np.arange(4)+(i-2.5)*w,m,w,yerr=e,color=COL[p],label=LAB[p],error_kw=dict(lw=0.5,capsize=1.2))
    ax[j].set_xticks(range(4)); ax[j].set_xticklabels(['equal','het','lossy','shift']); ax[j].set_ylabel(yl); ax[j].set_xlabel('Backhaul scenario')
ax[0].set_ylim(80,97)
ax[0].text(-0.16,1.02,'(a)',transform=ax[0].transAxes,fontsize=9); ax[1].text(-0.16,1.02,'(b)',transform=ax[1].transAxes,fontsize=9)
h,l=ax[0].get_legend_handles_labels(); fig.legend(h,l,ncol=6,loc='upper center',bbox_to_anchor=(0.5,1.07))
fig.tight_layout(); save(fig,'Fig5')
# Fig 6: vs load
fig,ax=plt.subplots(1,3,figsize=(6.85,2.3))
loads=[2,4,6]
for j,(metric,yl) in enumerate([('pdr','Packet delivery ratio (%)'),('delayMs','Mean end-to-end delay (ms)'),('bhDrops','Backhaul queue drops per run')]):
    for p in POLS:
        m=[];e=[]
        for L in loads:
            P=withmeans(M[M.load==L],metric); m.append(P[p].mean()); e.append(ci(P[p]))
        ax[j].errorbar(loads,m,yerr=e,color=COL[p],label=LAB[p],marker='o',ms=3,lw=1,capsize=1.5,elinewidth=0.5)
    ax[j].set_xticks(loads); ax[j].set_xlabel('Packets per second per source'); ax[j].set_ylabel(yl)
    ax[j].text(-0.24,1.08,'(%s)'%'abc'[j],transform=ax[j].transAxes,fontsize=9)
ax[2].set_yscale('symlog',linthresh=1); ax[2].set_ylim(0,1000)
h,l=ax[0].get_legend_handles_labels(); fig.legend(h,l,ncol=6,loc='upper center',bbox_to_anchor=(0.5,1.08))
fig.tight_layout(); save(fig,'Fig6')
# Fig 7: unseen settings, paired difference vs tuned
order=['flap','n100','heavy','gw4','fading','mix','gw2','fast']
names={'flap':'flap','n100':'n100','heavy':'heavy','gw4':'gw4','fading':'fading','mix':'mix','gw2':'gw2','fast':'fast'}
fig,ax=plt.subplots(1,2,figsize=(6.85,2.6),gridspec_kw={'width_ratios':[1.5,1]})
y=np.arange(len(order))
for k,(p,off) in enumerate([('DRL-GS-F',0.15),('DRL-GS-R',-0.15)]):
    for b,mk in [('tuned','o')]:
        d=[];e=[]
        for s in order:
            P=withmeans(G[G.sc==s],'pdr'); z=P[p]-P[b]; d.append(z.mean()); e.append(ci(z))
        ax[0].errorbar(d,y+off,xerr=e,fmt=mk,color=COL[p],ms=3.5,capsize=1.5,elinewidth=0.7,label=LAB[p])
ax[0].axvline(0,color='k',lw=0.5); ax[0].set_yticks(y); ax[0].set_yticklabels(order); ax[0].invert_yaxis()
ax[0].set_xlabel('PDR difference from tuned WLB (percentage points)'); ax[0].legend(loc='lower right')
ax[0].text(-0.12,1.02,'(a)',transform=ax[0].transAxes,fontsize=9)
# Fig 7b: where packets are lost in gw4
gw4=G[G.sc=='gw4']; pols=['minhop','tuned','fbwlb','F1','F2','F3','R1','R2','R3']
man=np.array([(gw4[gw4.pol==p].sent-gw4[gw4.pol==p].relayed).mean() for p in pols])
bhl=np.array([(gw4[gw4.pol==p].relayed-gw4[gw4.pol==p].received).mean() for p in pols])
yy=np.arange(len(pols))
ax[1].barh(yy,man,color='#6a6a6a',height=0.7,label='Lost inside the MANET')
ax[1].barh(yy,bhl,left=man,color='#e8a33d',height=0.7,label='Lost at or on the backhaul')
ax[1].set_yticks(yy); ax[1].set_yticklabels([LAB.get(p,p) for p in pols]); ax[1].invert_yaxis()
ax[1].set_xlabel('Packets lost per run in gw4')
ax[1].legend(loc='upper center',bbox_to_anchor=(0.45,1.2),fontsize=8,ncol=1,handlelength=1)
ax[1].text(-0.3,1.02,'(b)',transform=ax[1].transAxes,fontsize=9)
fig.tight_layout(); save(fig,'Fig7')
# Fig 4: training curves
T=os.path.join(HERE,'..','data','training_logs')+'/'
fig,ax=plt.subplots(1,2,figsize=(6.85,2.3),sharey=True)
for j,(files,names_,title) in enumerate([(['F1.csv','F2.csv','F3.csv'],['F1','F2','F3'],'Training regime F'),
                                  (['R1.csv','R2.csv','R3.csv'],['R1','R2','R3'],'Training regime R')]):
    for f,n,c in zip(files,names_,['#08519c','#6baed6','#3182bd'] if j==0 else ['#a63603','#fd8d3c','#e6550d']):
        d=pd.read_csv(T+f); r=d.meanReward.rolling(10,min_periods=1).mean()
        ax[j].plot(d.ep+1,r,color=c,lw=1,label=n)
    ax[j].set_xlabel('Training episode (300 s each)'); ax[j].legend(loc='lower right'); ax[j].set_title(title,fontsize=8)
    ax[j].text(-0.2 if j==0 else -0.06,1.1,'(%s)'%'ab'[j],transform=ax[j].transAxes,fontsize=9)
ax[0].set_ylabel('Mean reward per decision\n(moving average of 10 episodes)')
fig.tight_layout(); save(fig,'Fig4')
print('ok')
