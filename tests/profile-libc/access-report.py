"""Compare the uninstrumented J/K timings and validate the separate traces."""
from collections import Counter
import csv
from pathlib import Path
from statistics import median
import sys


def timings(name,rounds):
    with (Path('build')/f'access-{name}.csv').open(encoding='utf8') as f:
        rows=list(csv.DictReader(f))
    assert len(rows)==rounds*60
    print(name)
    for column in list(rows[0])[3:]:
        p50={}
        p95={}
        for tag in 'JK':
            batches=[sorted(float(r[column]) for r in rows
                            if r['variant']==tag and int(r['round'])==i)
                     for i in range(1,rounds+1)]
            assert all(len(b)==30 and b[0]>0 for b in batches)
            p50[tag]=[median(b) for b in batches]
            p95[tag]=median(b[28] for b in batches)
        j,k=median(p50['J']),median(p50['K'])
        wins=sum(a<b for a,b in zip(p50['K'],p50['J']))
        print(column,'J',j,'K',k,'reduction %',round(100*(1-k/j),3),'wins',wins)
        if name=='times':
            print('P95',p95)


def trace(tag):
    with Path(f'build/abc-t{tag}/lookup.csv').open(encoding='utf8') as f:
        rows=[r for r in csv.DictReader(f) if r['command']!='ls']
    assert rows and all(r['samples']=='30' for r in rows)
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
