"""a_wrong_times.py -- the timetable with wrong departure times (runs added afterwards, outside the Holm families)."""
import sys,io,contextlib,glob,numpy as np
from scipy import stats
import os
H=os.path.dirname(os.path.abspath(__file__)); W=H+'/../work/runs/'
def load(d,dirs):
    sys.argv=['a_moving.py',d]+dirs; g={'__name__':'x'}
    with contextlib.redirect_stdout(io.StringIO()) as o: exec(open(H+'/a_moving.py').read(),g)
    assert 'DIFFER' not in o.getvalue(),o.getvalue(); return g['c'],g['V'],g['S']
errs=[]
for f in glob.glob(W+'evalE?d/*.out'):
    for l in open(f):
        if l.startswith('TTERR'): errs.append(float(l.split(',')[4]))
e=np.array(errs); print('errors n',len(e),'min|e|',abs(e).min().round(1),'max|e|',abs(e).max().round(1),'late share',(e>0).mean().round(2))
for d,dirs in (('2d',[W+'eval2d',W+'evalT2d',W+'evalE2d']),('3d',[W+'eval3d',W+'evalT3d',W+'evalE3d'])):
    c,V,S=load(d,dirs)
    for p in('p600','p300'):
        for K in(1,2):
            a=c(p,f'k{K}.tterr'); out=f'{d} {p} K={K} on {a.mean():.2f}'
            for b in('fixed','tt','none'):
                z=a-c(p,'none' if b=='none' else f'k{K}.{b}'); h=stats.t.ppf(.975,9)*z.std(ddof=1)/10**.5
                out+=f' | -{b} {z.mean():+.2f} ± {h:.2f} above {int((z>0).sum())} p {stats.wilcoxon(z,zero_method="pratt").pvalue:.4f}'
            print(out)
