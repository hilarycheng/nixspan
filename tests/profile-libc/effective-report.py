"""Validate and summarize the Windows measurements without rounding inputs."""
from collections import defaultdict
import csv
from pathlib import Path
from statistics import median
import sys


def samples(name,groups,rounds,count):
    result=defaultdict(list)
    with (base/f'{prefix}-{name}.csv').open() as f:
        for row in csv.DictReader(f):
            key=tuple(row[k] for k in groups)
            series=result[key]
            assert (int(row['round']),int(row['sample']))==(1+len(series)//count,1+len(series)%count)
            series.append(row)
    assert all(len(s)==rounds*count for s in result.values())
    return result


args=[s for s in sys.argv[1:] if s!='--direct']
base=Path(args[0] if args else 'build')
tags='KLM' if '--direct' in sys.argv else 'JKL'
prefix='direct' if '--direct' in sys.argv else 'effective'
times=samples('times',['files','config','variant'],3,10)
assert len(times)==18
for n in ['32','1000','10000']:
    for config in ['missing','present']:
        series=[[float(r['prompt_ms']) for r in times[n,config,t]] for t in tags]
        first,second,last=map(median,series)
        print(n,config,'P50',*(round(x,3) for x in (first,second,last)),
              f'{tags[2]} vs {tags[1]} %',round(100*(second-last)/second,2),'P95',*(round(sorted(x)[28],2) for x in series))
exe=samples('exe',['variant'],6,30)
for key in exe[tags[0],][0]:
    if key.endswith('_us'):
        print(key,*(round(median(float(r[key]) for r in exe[tag,]),3) for tag in tags))
