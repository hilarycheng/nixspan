"""Compare the uninstrumented J/K timings and validate the separate traces."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from collections import Counter
import csv
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf


def timings(name,rounds):
    with (perf.PROFILE/f'access-{name}.csv').open(encoding='utf8') as f:
        rows=list(csv.DictReader(f))
    assert len(rows)==rounds*2*99
    for column in list(rows[0])[3:]:
        for tag in 'JK':
            batches=[sorted(float(r[column]) for r in rows
                            if r['variant']==tag and int(r['round'])==i)
                     for i in range(1,rounds+1)]
            assert all(len(b)==99 and b[0]>0 for b in batches)
            for batch, values in enumerate(batches, 1):
                perf.series(f'access {name} {tag} {column} batch {batch}', values)


def trace(tag):
    with ((perf.PROFILE/f'lookup-{tag}.csv') if 'NX_PROFILE_DIR' in os.environ else Path(f'build/abc-t{tag}/lookup.csv')).open(encoding='utf8') as f:
        rows=[r for r in csv.DictReader(f) if r['command']!='ls']
    assert rows and all(r['samples']=='99' for r in rows)
    print(tag,len(rows),Counter((r['api'],r['ntstatus']) for r in rows))
    return Counter((r['command'],r['api'],r['caller'],r['outer_span'],r['path'],
                    r['relative'],r['access'],r['disposition'],r['options'],r['ntstatus'])
                   for r in rows if r['api'] in ('NtCreateFile','NtOpenFile'))


if __name__=='__main__':
    if '--first' in sys.argv:
        timings('first',6)
    timings('exe',6)
    timings('times',8)
    j,k=trace('J'),trace('K')
    removed=j-k
    assert not k-j and sum(removed.values())==40
    assert all(r[1]=='NtCreateFile' and r[3]=='access' and r[6]=='0x100081'
               and r[-1] in ('C0000034','C000003A') for r in removed)
    print('removed',Counter(r[4] for r in removed.elements()))
