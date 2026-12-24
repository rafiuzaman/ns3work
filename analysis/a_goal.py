"""cchase (goal = connected coverage) against chase, fixed plan and swarm. Added afterwards, outside the Holm families."""
# Rule written before the runs: "the goal decides" only if cchase minus chase lies below 0 (whole interval) with one UAV and two districts at 600 and 300 s.
from paper_data import C
from scipy import stats
for d,ps in (('2d',('p600','p300','p0')),('3d',('p600','p300'))):
    c=C[d]
    for p in ps:
        for K in(1,2):
            a=c(p,f'k{K}.cchase'); out=f'{d} {p} K={K} n={len(a)} on {a.mean():.2f}'
            for b in('chase','fixed','swarm'):
                z=a-c(p,f'k{K}.{b}'); n=len(z); h=stats.t.ppf(.975,n-1)*z.std(ddof=1)/n**.5
                out+=f' | -{b} {z.mean():+.2f} ({z.mean()-h:+.2f} to {z.mean()+h:+.2f}) above {int((z>0).sum())} p {stats.wilcoxon(z,zero_method="pratt",method="exact" if n<=10 else "auto").pvalue:.4f}'
            print(out)
