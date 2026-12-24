"""a_losses.py -- fixed relays: where the tasks end, in % of all generated tasks."""
import io,contextlib
with contextlib.redirect_stdout(io.StringIO()):
    import a_fixed as bb
import numpy as np
c=lambda k,m:bb.cell(k,m)
print(f"{'setting':20s} gen  noSrv lostUp expired notServed lostRes late | onTime")
for k in [('base',x) for x in('none','k1.cover','k2.cover','k3.cover','k4.cover','k5.cover','k3.kmeans','k3.spread')]+[(s,x) for s in('q0_072','q0_018','r4','grid60') for x in('none','k3.cover')]:
    g=c(k,'generated'); p=lambda v:100*np.mean(v/g)
    ns,lu,ex,sv,rr,ot,arr,snt=[c(k,m) for m in('noServer','lostUpload','expired','served','resultRx','onTime','arrived','sent')]
    print(f"{'/'.join(k):20s}{g.mean():6.0f} {p(ns):5.1f} {p(lu):6.1f} {p(ex):6.1f} {p(arr-ex-sv):6.1f} {p(sv-rr):7.1f} {p(rr-ot):6.1f} | {p(ot):5.1f}  sum {p(ns+lu+ex+(arr-ex-sv)+(sv-rr)+(rr-ot)+ot):.1f}  sent-arr-lu {np.mean(snt-arr-lu):.1f}")
