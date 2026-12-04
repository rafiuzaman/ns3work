"""Figures 1-3 (workflow, network model, decision process)."""
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Ellipse, Rectangle, FancyArrowPatch, Circle, Polygon
import numpy as np, textwrap
plt.rcParams.update({'font.family':['Arial','Liberation Sans','DejaVu Sans'],'font.size':8,'pdf.fonttype':42,'ps.fonttype':42})
import os
OUT=os.path.join(os.path.dirname(os.path.abspath(__file__)),'figs')+'/'; os.makedirs(OUT,exist_ok=True)
BOX='#eef3fa'; EDGE='#3b5b84'; CYL='#f4efe1'; CYLE='#8a6d2f'; ACC='#d1573b'; FLOW='#2f6db5'
def save(fig,name):
    for ext in ['png','tif','eps','pdf']:
        kw={'dpi':600} if ext in('png','tif') else {}
        if ext=='tif': kw['pil_kwargs']={'compression':'tiff_lzw'}
        fig.savefig(OUT+name+'.'+ext,bbox_inches='tight',**kw)
    plt.close(fig)
def box(ax,x,y,w,h,text,fc=BOX,ec=EDGE,tc='black',bold=False,wrap=None,fs=8,shadow=True):
    if shadow:
        ax.add_patch(FancyBboxPatch((x-w/2+0.6,y-h/2-0.6),w,h,boxstyle='round,pad=0,rounding_size=1.6',fc='#bdbdbd',ec='none',zorder=1))
    ax.add_patch(FancyBboxPatch((x-w/2,y-h/2),w,h,boxstyle='round,pad=0,rounding_size=1.6',fc=fc,ec=ec,lw=0.8,zorder=2))
    t='\n'.join(textwrap.wrap(text,wrap)) if wrap else text
    ax.text(x,y,t,ha='center',va='center',fontsize=fs,color=tc,zorder=3,fontweight='bold' if bold else 'normal',linespacing=1.15)
def cyl(ax,x,y,w,h,text,wrap=None,fs=8):
    e=h*0.18
    ax.add_patch(Rectangle((x-w/2,y-h/2+e/2),w,h-e,fc=CYL,ec='none',zorder=2))
    ax.add_patch(Ellipse((x,y-h/2+e/2),w,e,fc=CYL,ec=CYLE,lw=0.8,zorder=2))
    ax.add_patch(Rectangle((x-w/2,y-h/2+e/2),w,h-e,fc=CYL,ec='none',zorder=2.1))
    ax.plot([x-w/2,x-w/2],[y-h/2+e/2,y+h/2-e/2],color=CYLE,lw=0.8,zorder=2.2); ax.plot([x+w/2,x+w/2],[y-h/2+e/2,y+h/2-e/2],color=CYLE,lw=0.8,zorder=2.2)
    ax.add_patch(Ellipse((x,y+h/2-e/2),w,e,fc=CYL,ec=CYLE,lw=0.8,zorder=2.3))
    t='\n'.join(textwrap.wrap(text,wrap)) if wrap else text
    ax.text(x,y-e/4,t,ha='center',va='center',fontsize=fs,zorder=3,linespacing=1.15)
def arr(ax,p,q,col='#555555',lw=0.9,ms=8,ls='-',cs='arc3'):
    ax.add_patch(FancyArrowPatch(p,q,arrowstyle='-|>',mutation_scale=ms,color=col,lw=lw,ls=ls,zorder=1.5,connectionstyle=cs,shrinkA=0,shrinkB=0))
def term(ax,x,y,text):
    ax.add_patch(Ellipse((x,y),14,5.5,fc='#ffffff',ec='black',lw=0.9,zorder=2)); ax.text(x,y,text,ha='center',va='center',fontweight='bold',zorder=3)

# ---------------- Fig 1: workflow ----------------
fig=plt.figure(figsize=(6.85,7.8)); ax=fig.add_axes([0,0,1,1]); ax.set_xlim(0,100); ax.set_ylim(-8,108); ax.axis('off')
term(ax,50,103,'Start')
box(ax,50,92,40,8,'Define the IIM scenarios: area, mobility model, CBR load and the rate, delay, loss and change events of every gateway backhaul',wrap=50)
cyl(ax,13,92,20,10,'Named scenarios: equal, het, lossy, shift (three gateways)',wrap=22)
cyl(ax,87,92,20,10,'Random-network grids: 2-4 gateways, rates, delays, losses, speeds',wrap=22)
box(ax,50,79,52,8,'ns-3.48 IIM simulator: 802.11b MANET with AODV, hybrid gateway discovery, gateway relay of the data, delivery reports from the Internet host',wrap=62)
box(ax,16,64,27,11,'Training regime F: named scenarios only, 80 episodes of 300 s, training seeds 7, 8, 9',wrap=30)
box(ax,49,64,30,11,'Training regime R: 60% of episodes on random networks with 2-4 gateways and speeds up to 15 m/s, 150 episodes, seeds 21, 22, 23',wrap=34)
box(ax,84,64,26,11,'Baseline tuning: grid search on the training seeds for Tuned WLB, FB-WLB and D-UCB',wrap=29)
box(ax,32,49,46,9,'DQN training through ns3-ai Gym: one shared candidate-scoring Q-network (14-32-32-1), ε-greedy, replay buffer, target network',wrap=56)
cyl(ax,84,49,22,10,'Selected weights and constants of the baselines',wrap=24)
cyl(ax,32,36,30,9,'Q-network files F1-F3 and R1-R3',wrap=34)
box(ax,50,22,62,10,'Paired evaluation on seeds 11-20 with inline C++ inference: main comparison (M), ablations (A), unseen settings (G) and decision interval (S), 7,530 runs in total',wrap=70)
cyl(ax,13,9,20,9,'Per-run result records (CSV)',wrap=16)
box(ax,50,9,40,8,'Paired statistics: mean difference with 95% CI, Wilcoxon signed-rank test, Holm correction',wrap=46)
box(ax,88,9,20,9,'Results: delivery, delay, switches, backhaul drops, overhead',fc=ACC,ec='#8f2f1a',tc='white',bold=True,wrap=20)
# arrows
arr(ax,(50,100.2),(50,96)); arr(ax,(23,92),(30,92)); arr(ax,(77,92),(70,92))
arr(ax,(50,88),(50,83))
arr(ax,(40,75),(18,69.5)); arr(ax,(50,75),(49,69.5)); arr(ax,(60,75),(82,69.5))
arr(ax,(16,58.5),(24,53.5)); arr(ax,(49,58.5),(40,53.5)); arr(ax,(84,58.5),(84,54))
arr(ax,(32,44.5),(32,40.5))
arr(ax,(32,31.5),(38,27),col=FLOW,lw=1.8,ms=10); arr(ax,(84,44),(66,27),col=FLOW,lw=1.8,ms=10)
arr(ax,(30,17),(17,13.5),col=FLOW,lw=1.8,ms=10); arr(ax,(23,9),(30,9),col=FLOW,lw=1.8,ms=10); arr(ax,(70,9),(78,9),col=FLOW,lw=1.8,ms=10)
# legend (one row at the bottom)
ly=-3.5
ax.add_patch(Rectangle((4,ly-3.2),93,6.4,fc='white',ec='#777777',lw=0.6,zorder=1))
ax.text(8,ly,'Legend:',fontweight='bold',va='center')
ax.add_patch(FancyBboxPatch((20,ly-1.5),5,3,boxstyle='round,pad=0,rounding_size=0.8',fc=BOX,ec=EDGE,lw=0.8)); ax.text(26.5,ly,'Process step',va='center')
cyl(ax,42.5,ly,5,3.8,''); ax.text(46,ly,'Data or file',va='center')
ax.add_patch(FancyBboxPatch((59,ly-1.5),5,3,boxstyle='round,pad=0,rounding_size=0.8',fc=ACC,ec='#8f2f1a',lw=0.8)); ax.text(65.5,ly,'Final output',va='center')
arr(ax,(77,ly),(82,ly),col=FLOW,lw=1.8,ms=9); ax.text(83.5,ly,'Flow to results',va='center')
save(fig,'Fig1')

# ---------------- Fig 2: system model ----------------
fig=plt.figure(figsize=(6.85,4.3)); ax=fig.add_axes([0,0,1,1]); ax.set_xlim(-60,1320); ax.set_ylim(-80,1080); ax.axis('off'); ax.set_aspect('equal')
ax.add_patch(Rectangle((0,0),1000,600,fc='#fafafa',ec='black',lw=0.8))
ax.text(500,-45,'MANET area 1000 m x 600 m, 50 mobile nodes (RWP, RD or GM, 1-5 m/s)',ha='center')
rng=np.random.default_rng(4); P=rng.uniform([20,20],[980,580],size=(50,2))
src=[3,11,17,22,29,33,38,41,45,48]
ax.scatter(P[:,0],P[:,1],s=6,c='#7f7f7f',zorder=3)
ax.scatter(P[src,0],P[src,1],s=14,c=FLOW,zorder=4)
GW=[(100,300),(500,300),(900,300)]
bh=['512 kb/s, 20 ms','128 kb/s\n80 ms','512 kb/s, 20 ms']
host=(500,930)
ax.add_patch(FancyBboxPatch((host[0]-150,host[1]-40),300,80,boxstyle='round,pad=0,rounding_size=20',fc='#fff7e8',ec=CYLE,lw=0.9,zorder=3))
ax.text(host[0],host[1],'Internet host (sink)',ha='center',va='center',zorder=4)
for i,(x,y) in enumerate(GW):
    ax.add_patch(Rectangle((x-18,y-18),36,36,fc=ACC,ec='#8f2f1a',zorder=5)); ax.text(x,y-48,'G%d'%(i+1),ha='center',fontweight='bold',zorder=6)
    ax.plot([x,host[0]+(i-1)*80],[y+18,host[1]-40],color='#8a6d2f',lw=1.6,zorder=2)
    # queue icon
    fr=[0.62,0.68,0.62][i]; qx,qy=x+(host[0]+(i-1)*80-x)*fr,y+18+(host[1]-40-y-18)*fr
    for k in range(4): ax.add_patch(Rectangle((qx-28+k*14,qy-8),12,16,fc='white' if k<2 else '#e8a33d',ec='#8a6d2f',lw=0.6,zorder=4))
    ax.text(qx+(40 if i==2 else -40),qy-4,bh[i],ha='left' if i==2 else 'right',va='center',fontsize=8)
cc=Circle(GW[0],250,fc='none',ec='#999999',ls='--',lw=0.6); ax.add_patch(cc); cc.set_clip_path(Rectangle((0,0),1000,600,transform=ax.transData)); ax.annotate('',xy=(100,50),xytext=(100,300),arrowprops=dict(arrowstyle='<->',color='#999999',lw=0.6)); ax.text(110,150,'250 m',color='#666666',fontsize=8)
# advertisement rings around G1
for r in [60,100]:
    ax.add_patch(matplotlib.patches.Arc(GW[0],2*r,2*r,theta1=-60,theta2=60,color='#2b8cbe',lw=0.8))
ax.text(215,395,'GW_ADV every 5 s\n(TTL 4 hops)',fontsize=8,color='#2b8cbe',va='bottom',bbox=dict(fc='#fafafa',ec='none',pad=1),zorder=6)
# a multi-hop data path from a source to G3
s=P[src[2]]; path=[tuple(s)]
path=[(640,470),(720,420),(800,370),(900,318)]
ax.scatter([p[0] for p in path[:-1]],[p[1] for p in path[:-1]],s=14,c=[FLOW,'#7f7f7f','#7f7f7f'],zorder=4)
for a_,b_ in zip(path[:-1],path[1:]): arr(ax,a_,b_,col=FLOW,lw=1.4,ms=7)
ax.text(625,490,'source S',ha='center',color=FLOW,fontsize=8)
# feedback path
arr(ax,(host[0]+70,host[1]-42),(905,340),col='#4c9a5b',lw=1.0,ls='--',cs='arc3,rad=-0.25')
arr(ax,(882,295),(650,455),col='#4c9a5b',lw=1.0,ls='--',cs='arc3,rad=-0.35')
ax.text(1000,800,'delivery report\n(every 1 s, relayed\nby the gateway)',color='#4c9a5b',fontsize=8)
ax.text(700,40,'AODV route inside the MANET;\ndata tunneled to the chosen gateway',ha='center',fontsize=8,color='#333333',bbox=dict(fc='#fafafa',ec='none',pad=1),zorder=6)
# legend
lx,ly=1045,560
ax.scatter([lx],[ly],s=14,c=FLOW); ax.text(lx+25,ly,'source (10)',va='center',fontsize=8)
ax.scatter([lx],[ly-55],s=6,c='#7f7f7f'); ax.text(lx+25,ly-55,'mobile node',va='center',fontsize=8)
ax.add_patch(Rectangle((lx-12,ly-122),24,24,fc=ACC,ec='#8f2f1a')); ax.text(lx+25,ly-110,'gateway',va='center',fontsize=8)
ax.plot([lx-15,lx+15],[ly-165,ly-165],color='#8a6d2f',lw=1.6); ax.text(lx+25,ly-165,'wired backhaul',va='center',fontsize=8)
for k in range(2): ax.add_patch(Rectangle((lx-15+k*15,ly-228),13,16,fc='white' if k==0 else '#e8a33d',ec='#8a6d2f',lw=0.6))
ax.text(lx+25,ly-220,'drop-tail queue\n(50 packets)',va='center',fontsize=8)
arr(ax,(lx-15,ly-280),(lx+15,ly-280),col=FLOW,lw=1.4,ms=7); ax.text(lx+25,ly-280,'data path',va='center',fontsize=8)
arr(ax,(lx-15,ly-330),(lx+15,ly-330),col='#4c9a5b',lw=1.0,ls='--',ms=7); ax.text(lx+25,ly-330,'delivery report',va='center',fontsize=8)
save(fig,'Fig2')

# ---------------- Fig 3: decision process ----------------
fig=plt.figure(figsize=(6.85,3.5)); ax=fig.add_axes([0,0,1,1]); ax.set_xlim(0,100); ax.set_ylim(0,52); ax.axis('off')
# gateway table
ax.text(11,49,'Gateway table of source S',ha='center',fontweight='bold')
rows=['G1','G2','G3']
for i,g in enumerate(rows):
    y=42-i*7
    box(ax,11,y,18,5.2,'%s: advertised load\n+ delivery feedback'%g,fs=8,shadow=False)
    box(ax,33,y,14,5.2,'x_%d (14 features)'%(i+1),fc='#ffffff',fs=8,shadow=False)
    arr(ax,(20,y),(26,y))
    arr(ax,(40,y),(47,30))
# Q-network
for k,(n,x) in enumerate([(7,52),(9,59),(9,66),(1,73)]):
    ys=np.linspace(22,38,n) if n>1 else [30]
    for yy in ys: ax.add_patch(Circle((x,yy),0.9,fc='#dbe6f4' if k<3 else ACC,ec=EDGE,lw=0.5,zorder=3))
    if k>0:
        for y1 in prev:
            for y2 in ys: ax.plot([px,x],[y1,y2],color='#b0c4de',lw=0.25,zorder=2)
    prev,px=ys,x
ax.text(62.5,41,'Shared Q-network\n14-32-32-1 (tanh)',ha='center',va='bottom')
ax.text(62.5,17.5,'applied to each valid gateway in turn',ha='center',fontsize=8)
box(ax,86,36,20,7,'Q(x_1), Q(x_2), Q(x_3)',fc='#ffffff',fs=8,shadow=False)
box(ax,86,25,20,7,'choose the gateway with\nthe largest Q (every 2 s)',fc=ACC,ec='#8f2f1a',tc='white',fs=8,shadow=False)
arr(ax,(74.5,30),(76,35)); arr(ax,(86,32.5),(86,28.5))
# training loop (dashed)
ax.add_patch(FancyBboxPatch((2,1.5),96,12,boxstyle='round,pad=0,rounding_size=1.5',fc='none',ec='#777777',ls='--',lw=0.7))
ax.text(4,11.2,'Training only (ns3-ai Gym)',fontsize=8,fontstyle='italic',color='#555555')
box(ax,84,5.5,27,5.5,'ns-3 episode returns the reward\nr of the previous decision of S',fs=8,shadow=False)
box(ax,57,5.5,22,5.5,'replay buffer of\n(x_chosen, r, next table)',fs=8,shadow=False)
box(ax,29,5.5,26,5.5,'target r + γ max Q_target,\nAdam update, ε-greedy',fs=8,shadow=False)
arr(ax,(70.5,5.5),(68,5.5)); arr(ax,(46,5.5),(42,5.5))
arr(ax,(86,21.5),(86,8.3),ls='--')
arr(ax,(32,8.3),(52,21),ls='--'); ax.text(36,15.5,'updated weights',fontsize=8,color='#555555')
save(fig,'Fig3')
print('ok')
