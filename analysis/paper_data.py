"""paper_data.py -- loads the evaluation runs for paper_tables.py, paper_figures.py and a_goal.py. C['2d'](shift,setting,field) returns the
ten trace values, for instance C['2d']('p600','k1.chase','onTimePct'); bb.cell does the same for the fixed relays."""
import os,sys,io,contextlib
H=os.path.dirname(os.path.abspath(__file__)); W=os.path.join(H,'..','work','runs'); sys.path.insert(0,H)
def load(d):
    old=sys.argv; sys.argv=['a_moving.py',d]+[os.path.join(W,f'{n}{d}') for n in('eval','evalT','evalE','evalC')]; g={'__name__':'x','__file__':os.path.join(H,'a_moving.py')}
    with contextlib.redirect_stdout(io.StringIO()) as o: exec(open(os.path.join(H,'a_moving.py')).read(),g)
    sys.argv=old; assert 'DIFFER' not in o.getvalue(); return g['c']
C={d:load(d) for d in('2d','3d')}
with contextlib.redirect_stdout(io.StringIO()): import a_fixed as bb
