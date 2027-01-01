"""Alternate installed H and the private H lifecycle build in the Windows VM."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import csv
from pathlib import Path
import runpy
from statistics import median
import importlib.util

here=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location("flow",here/"measure.py")
flow=importlib.util.module_from_spec(spec)
spec.loader.exec_module(flow)
lab=Path('build/flow-h').resolve()
bench=runpy.run_path(str(here.parent/'profile-libc/abc.py'))['bench']
flow.fixture.LAB=lab
flow.fixture.REPO=lab/'home/case-io/repo'
flow.fixture.LOG=lab/'flow.bin'
commands=flow.fixture.COMMANDS
details='request peer pin register duplicate response ldr lookup_entry'.split()
columns=['handles','gap_before','overlap_wait','connect','total',*flow.fields,*details]
groups={name:[] for name in commands+['[git]','[prompt children]']}
summary=[]


def profile():
    flow.wall=[]
    flow.fixture.run(flow.timed_run)
    assert len(flow.wall)==109
    rows=list(flow.read(flow.fixture.LOG,detail=True))
    assert len(rows)==693
    for i in range(99):
        batch=rows[7*i:7*i+7]
        for name,row in zip(commands,batch,strict=True):
            groups[name].append(row)
        for name,n in [('[git]',5),('[prompt children]',6)]:
            block=batch[1:n+1]
            sums=[sum(values) for values in zip(*block)]
            sums[:2]=[0,0]  # A handle count and pre-command gaps aren't additive.
            groups[name].append(sums)
        assert abs(sum(sums[5:23])-sums[4])<1e-6
        assert abs(sums[3]+sum(sums[23:29])-sums[7])<1e-6
        assert abs(sum(sums[29:])-sums[13])<1e-6
    return flow.wall[10:]


def report():
    header=['command','handles',*[k+'_ms' for k in columns[1:]]]
    with (flow.perf.PROFILE/'h-phases.csv').open('w',newline='') as file:
        writer=csv.writer(file)
        writer.writerow(header)
        for name,samples in groups.items():
            for key, values in zip(columns, zip(*samples), strict=True):
                for start in range(0,len(values),flow.fixture.N):
                    flow.perf.series(f'{name} {key} batch {start//flow.fixture.N}', values[start:start+flow.fixture.N])
            row=[round(median(series),5) for series in zip(*samples)]
            if name.startswith('['):
                row[:2]=['','']
            writer.writerow([name,*row])
            print(name,row,flush=True)
    with (flow.perf.PROFILE/'h-samples.csv').open('w',newline='') as file:
        writer=csv.writer(file)
        writer.writerow(['round','sample',*header])
        for name in commands:
            for i,row in enumerate(groups[name]):
                writer.writerow([1+i//99,1+i%99,name,*[round(v,6) for v in row]])
    with (flow.perf.PROFILE/'h-wall.csv').open('w',newline='') as file:
        writer=csv.writer(file)
        writer.writerow(['round','sample','plain_ms','traced_ms','children_ms','outside_ms'])
        writer.writerows(summary)
    for name,series in zip(['plain','traced','children','outside'],list(zip(*summary))[2:]):
        for offset in range(0, len(series), flow.fixture.N):
            flow.perf.series(f'{name} wall ms batch {offset//flow.fixture.N}', series[offset:offset+flow.fixture.N])


if __name__=='__main__':
    for i in range(4):
        if i%2:
            traced=profile()
            plain=bench('H')
        else:
            plain=bench('H')
            traced=profile()
        children=groups['[prompt children]'][-99:]
        for j,(p,t,row) in enumerate(zip(plain,traced,children,strict=True)):
            summary.append([i+1,j+1,p,t,round(row[4],6),round(t-row[4],6)])
        print('round',i+1,'plain',median(plain),'traced',median(traced),flush=True)
    report()
