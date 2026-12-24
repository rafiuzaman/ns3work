"""paper_figures.py -- the result plots of the paper (Figs. 5 to 8), written to ../work/figures. Run tools/unpack.sh first."""
import sys,io,contextlib,glob,os,json,numpy as np
from scipy import stats
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from paper_data import C,bb
OUT=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','work','figures',''); os.makedirs(OUT,exist_ok=True)
plt.rcParams.update({'font.family':'DejaVu Sans','font.size':8.5,'axes.spines.top':False,'axes.spines.right':False,'axes.linewidth':.8,'savefig.dpi':600,'pdf.fonttype':42})
B,O,G,K='#1f5fa8','#c8641e','#2f8f6b','#333333'
t9=stats.t.ppf(.975,9); c2,c3=C['2d'],C['3d']
ci=lambda z:(z.mean(),t9*z.std(ddof=1)/10**.5)
def save(f,n): f.savefig(OUT+n+'.pdf',bbox_inches='tight'); f.savefig(OUT+n+'.png',bbox_inches='tight',dpi=300); plt.close(f)
# --- fixed relays
f,a=plt.subplots(1,2,figsize=(6.6,2.6),gridspec_kw={'width_ratios':[1,1.35],'wspace':.55}); a=[None,*a]
lab=['Expected\ndelivery','Traffic\ncenters','Even\nspread']; z=[ci(bb.cell(('base',k),'onTimePct')) for k in('k3.cover','k3.kmeans','k3.spread')]
for i,(v,h) in enumerate(z): a[1].bar(i,v,.62,color=[B,'#9db9d8','#ffffff'][i],edgecolor=B,lw=1); a[1].errorbar(i,v,h,color=K,capsize=2.5,lw=1); a[1].text(i,v+h+1,f'{v:.1f}',ha='center')
a[1].set(xticks=range(3),ylim=(0,55),ylabel='Tasks on time (%)'); a[1].set_xticklabels(lab,fontsize=8)
S=[('40 vehicles','n40'),('80 vehicles','n80'),('100 vehicles','n100'),('2 RSUs','r2'),('4 RSUs','r4'),('Half load','q0_018'),('Double load','q0_072'),('Grid, 60 veh.','grid60'),('Grid, 100 veh.','grid100')]
for i,(l,s) in enumerate(S): v,h=ci(bb.cell((s,'k3.cover'),'onTimePct')-bb.cell((s,'none'),'onTimePct')); a[2].errorbar(v,-i,xerr=h,color=B if 'Grid' not in l else O,marker='o' if 'Grid' not in l else 's',ms=4.5,capsize=2.5,lw=1.2)
a[2].axvline(0,color='#888',lw=.8); a[2].set(yticks=[-i for i in range(len(S))],xlabel='Gain over no UAV (points)'); a[2].set_yticklabels([l for l,_ in S],fontsize=8)
for q,l in zip(a[1:],('(a) Way of placing three UAVs','(b) Gain of three UAVs')): q.set_title(l,loc='left',fontsize=9,fontweight='bold')
save(f,'f_fixed')
# --- movement: gain over the fixed plan
P=[('tt','Timetable','o'),('tterr','Timetable, wrong times','o'),('chase','Chase','s'),('aura','Cost-aware chase','^'),('cchase','Coverage chase','D'),('swarm','Coverage swarm','D'),('oracle','True positions (ref.)','v'),('jump','No flight time (ref.)','P')]
f,a=plt.subplots(2,2,figsize=(7.2,5.4),sharey=True,sharex='row',gridspec_kw={'wspace':.08,'hspace':.42})
for r,(c,nm,ps) in enumerate(((c2,'Two districts',('p600','p300','p0')),(c3,'Three districts',('p600','p300')))):
    for k in(1,2):
        q=a[r,k-1]; q.axvline(0,color='#888',lw=.8); off=np.linspace(.25,-.25,3)
        for i,(p,l,m) in enumerate(P):
            for j,s in enumerate(ps):
                if s=='p0' and p in('tt','tterr'): continue
                v,h=ci(c(s,f'k{k}.{p}')-c(s,f'k{k}.fixed'))
                q.errorbar(v,-i+off[j],xerr=h,color=[B,O,G][j],marker='osD'[j],ms=4,capsize=2,lw=1.1,mfc=[B,O,'white'][j])
        q.set(yticks=[-i for i in range(len(P))],ylim=(-len(P)+.4,.6)); q.set_yticklabels([l for _,l,_ in P]); q.set_title(f"({'abcd'[2*r+k-1]}) {nm}, {['one UAV','two UAVs'][k-1]}",loc='left',fontsize=9,fontweight='bold')
        for i in range(len(P)-1): q.axhline(-i-.5,color='#eee',lw=.7,zorder=0)
        if r==1: q.set_xlabel('Gain over the fixed plan (points)')
h=[plt.Line2D([],[],color=[B,O,G][j],marker='osD'[j],mfc=[B,O,'white'][j],ms=4.5,lw=1.1,label=l) for j,l in enumerate(('Shift every 600 s','Shift every 300 s','No shift'))]
f.legend(handles=h,loc='lower center',ncol=3,frameon=False,bbox_to_anchor=(.5,-.045)); save(f,'f_moving')
# --- where the tasks go
J={}
for d,c,ps in(('2d',c2,('p600',)),('3d',c3,('p600',))):
    for k in ['none']+[f'k{K_}.{x}' for K_ in(1,2) for x in('fixed','tt','chase','cchase','swarm')]:
        g=c('p600',k,'generated'); s_=lambda x:(100*x/g).mean(); ns,lu,ex,sv,rr,ot=[c('p600',k,m) for m in('noServer','lostUpload','expired','served','resultRx','onTime')]
        J[f'{d}.p600.{k}']=[s_(ns),s_(lu),s_(ex),s_(sv-rr),s_(rr-ot),s_(ot)]
f,a=plt.subplots(1,2,figsize=(7.2,3.2),sharey=True,gridspec_kw={'wspace':.07})
col=['#1f5fa8','#9db9d8','#e9e9e9','#f0b58c','#c8641e','#5b5b5b']; ht=['','','///','','','']; N=['On time','Too late','Expired at the server','Result lost on the way back','Task lost on the way up','No server known']
for q,d,t in((a[0],'2d','(a) Two districts'),(a[1],'3d','(b) Three districts')):
    R=['none','k1.fixed','k1.tt','k1.chase','k1.cchase','k1.swarm','k2.fixed','k2.tt','k2.chase','k2.cchase','k2.swarm']; ypos=[0,-1.3,-2.3,-3.3,-4.3,-5.3,-6.6,-7.6,-8.6,-9.6,-10.6]
    for y0,k in zip(ypos,R):
        v=J[f'{d}.p600.{k}']; s=[v[5],v[4],v[2],v[3],v[1],v[0]]; l=0
        for i,x in enumerate(s): q.barh(y0,x,.8,left=l,color=col[i],hatch=ht[i],edgecolor='white',lw=.6,label=N[i] if y0==0 else None); l+=x
        q.text(s[0]/2,y0,f'{s[0]:.0f}',ha='center',va='center',color='white',fontsize=7.5); q.text(100-s[5]-s[4]/2,y0,f'{s[4]:.0f}',ha='center',va='center',color='white',fontsize=7.5)
    q.set(yticks=ypos,xlim=(0,100),xlabel='Share of all tasks (%)'); q.set_yticklabels(['No UAV','1: fixed plan','1: timetable','1: chase','1: coverage chase','1: coverage swarm','2: fixed plan','2: timetable','2: chase','2: coverage chase','2: coverage swarm']); q.set_title(t,loc='left',fontsize=9,fontweight='bold')
f.legend(*a[0].get_legend_handles_labels(),loc='lower center',ncol=3,frameon=False,bbox_to_anchor=(.5,-.2),fontsize=8); save(f,'f_tasks')
# --- coverage or expected delivery?
f,a=plt.subplots(1,2,figsize=(7.2,2.6),sharey=True,gridspec_kw={'wspace':.08}); from collections import defaultdict
pts=[]
for c,d,ps in((c2,'2',('p600','p300','p0')),(c3,'3',('p600','p300'))):
    for s in ps:
        for k in ['none']+[f'k{K_}.{p}' for K_ in(1,2) for p in('fixed','tt','chase','aura','cchase','swarm','oracle','jump')]:
            try: pts.append((100*c(s,k,'u_cov').mean(),c(s,k,'u_val').mean(),c(s,k).mean(),k,d))
            except KeyError: pass
st={'none':('X',K,K,'No UAV'),'swarm':('D',O,O,'UAVs moved for coverage'),'o':('o',B,'white','All other UAV settings')}
for i,(q,xl) in enumerate(zip(a,('Vehicles covered (%)','Expected delivery'))):
    for key in('o','swarm','none'):
        w=[p for p in pts if (p[3]=='none' if key=='none' else p[3].endswith(('swarm','cchase')) if key=='swarm' else p[3]!='none' and not p[3].endswith(('swarm','cchase')))]; m,e,fc,l=st[key]
        q.scatter([p[i] for p in w],[p[2] for p in w],marker=m,edgecolor=e,facecolor=fc,s=26,lw=1.1,label=l,zorder=3)
    r=stats.spearmanr([p[i] for p in pts],[p[2] for p in pts])[0]; q.set_xlabel(xl); q.set_title(f"({'ab'[i]}) rank correlation {r:.2f}",loc='left',fontsize=9,fontweight='bold'); q.grid(color='#eee',lw=.7)
a[0].set_ylabel('Tasks on time (%)'); a[0].legend(frameon=False,fontsize=7.6,loc='upper left'); save(f,'f_cov'); print(len(pts))

for d in '23':
    w=[p for p in pts if p[4]==d]; print(d,len(w),[round(stats.spearmanr([p[i] for p in w],[p[2] for p in w])[0],2) for i in(0,1)])
