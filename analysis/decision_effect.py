import numpy as np,glob,sys,os
B=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..')
N=['hops','aiql','gwQ','util','nReg','rate','lat','age','isCur','fbRatio','fbDelay','fbAge','ownQ','nValid']
class Net:
    def __init__(s,m):
        L=open(f'{B}/models/{m}.txt').read().split('\n'); sz=[int(x) for x in L[0].split()]; s.W=[];s.b=[];k=1
        for a,b in zip(sz[:-1],sz[1:]): s.W.append(np.array(L[k].split(),float).reshape(b,a)); s.b.append(np.array(L[k+1].split(),float)); k+=2
        s.mu=np.array(L[k].split(),float); s.sd=np.array(L[k+1].split(),float); s.sd=np.where(s.sd>1e-9,s.sd,1)
    def q(s,X,ret=False):
        h=(X-s.mu)/s.sd
        for i,(W,b) in enumerate(zip(s.W,s.b)):
            h=h@W.T+b
            if i<len(s.W)-1: h=np.tanh(h)
            if i==0: h1=h
        return (h[:,0],h1) if ret else h[:,0]
def load(m):
    A=[]
    for i,f in enumerate(sorted(glob.glob(f'{B}/data/decision_logs/{m}-s1[123].csv.gz'))):
        a=np.loadtxt(f,delimiter=',',usecols=range(18)); a[:,0]+=i*1e6; A.append(a)
    return np.vstack(A)
if __name__=='__main__':
    import json; OUT={}
    for m in ['F1','F2','F3','R1','R2','R3']:
        try: a=load(m)
        except Exception as e: print(m,e); continue
        n=Net(m); X=a[:,4:]; did=a[:,0]; four=X[:,13]==4
        X3=X.copy(); X3[:,13]=3; q4,h4=n.q(X,True); q3,h3=n.q(X3,True)
        ds,ix=np.unique(did,return_index=True); ends=np.append(ix[1:],len(did)); nd=fl=0; c3=[];c4=[]; sp3=[];sp4=[]
        for i,j in zip(ix,ends):
            if X[i,13]!=4: continue
            nd+=1; k3=i+q3[i:j].argmax(); k4=i+q4[i:j].argmax(); fl+=k3!=k4; c3.append(X[k3]); c4.append(X[k4]); sp3.append(np.ptp(q3[i:j])); sp4.append(np.ptp(q4[i:j]))
        c3=np.array(c3);c4=np.array(c4)
        sat=lambda h:(np.abs(h[four])>0.95).mean()
        print(m,'decisions',len(ds),'with 4 valid',nd,f'choice changes {100*fl/nd:.1f}% | hops chosen {c3[:,0].mean():.2f} -> {c4[:,0].mean():.2f} | aiql {c3[:,1].mean():.1f} -> {c4[:,1].mean():.1f} | fbRatio {c3[:,9].mean():.3f}->{c4[:,9].mean():.3f} | rate {c3[:,5].mean():.2f}->{c4[:,5].mean():.2f} | current kept {100*c3[:,8].mean():.0f}->{100*c4[:,8].mean():.0f}% | nearest hops share {np.nan:.0f} | sat units {sat(h3):.2f}->{sat(h4):.2f} | spread Q {np.mean(sp3):.2f}->{np.mean(sp4):.2f} | z={(4-n.mu[13])/n.sd[13]:.1f}')
        OUT[m]=dict(z=float((4-n.mu[13])/n.sd[13]),chg=100*fl/nd,n=nd,h3=float(c3[:,0].mean()),h4=float(c4[:,0].mean()),k3=float(100*c3[:,8].mean()),k4=float(100*c4[:,8].mean()),f3=float(c3[:,9].mean()),f4=float(c4[:,9].mean()))
    json.dump(OUT,open(f'{B}/analysis/decision_effect.json','w'),indent=1)
