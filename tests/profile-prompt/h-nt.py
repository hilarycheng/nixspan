"""Use the separate pH build. POSIX inclusive time overlaps its nested NT calls."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import importlib.util
import csv
from statistics import median
spec=importlib.util.spec_from_file_location('fixture','tests/profile-libc/measure.py')
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
m.LAB=Path('build/abc-pH').resolve()
m.REPO=m.LAB/'home/case-io/repo'
m.LOG=m.LAB/'trace.bin'
m.run()
frames=[f for _,f in m.decode()]
with open(m.perf.PROFILE/'h-nt.csv','w',newline='') as f:
    w=csv.writer(f)
    w.writerow(['command','api','calls_p50','inclusive_ms_p50','self_ms_p50'])
    for i,name in enumerate(m.COMMANDS):
        rows=frames[i::7]
        assert len(rows)==m.N
        vals=[]
        for api in set().union(*rows):
            if api.startswith('Nt') or api in ('follow_prefix','stat','fstat','lstat','open','read','close','access','fstatat','opendir','readdir'):
                cols=list(zip(*(r.get(api,[0]*4) for r in rows)))
                for key, values in zip(('calls','inclusive us','self us','NT calls'),cols):
                    m.perf.series(f'{name} {api} {key}', values)
                n,t,s,_=map(median,cols)
                vals.append((round(t/1000,5),api,n,round(s/1000,5)))
        for t,a,n,s in sorted(vals,reverse=True):w.writerow([name,a,n,t,s])
        if i in (3,5):print(name,sorted(vals,reverse=True)[:9])
