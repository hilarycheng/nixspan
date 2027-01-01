"""Validate and summarize the Windows measurements without rounding inputs."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from collections import defaultdict
import csv
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf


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
base=Path(args[0]) if args else perf.PROFILE
tags='KLM' if '--direct' in sys.argv else 'JKL'
prefix='direct' if '--direct' in sys.argv else 'effective'
times=samples('times',['files','config','variant'],3,99)
assert len(times)==18
for (files, config, tag), rows in times.items():
    assert files in ('32', '1000', '10000') and config in ('missing', 'present') and tag in tags
    for offset in range(0, len(rows), perf.ROUNDS):
        perf.series(f'{prefix} {files} {config} {tag} prompt ms batch {offset//perf.ROUNDS+1}',
                    (float(row['prompt_ms']) for row in rows[offset:offset+perf.ROUNDS]))
exe=samples('exe',['variant'],6,99)
for tag in tags:
    rows=exe[tag,]
    for key in rows[0]:
        if key.endswith('_us'):
            for offset in range(0, len(rows), perf.ROUNDS):
                perf.series(f'{prefix} {tag} {key} batch {offset//perf.ROUNDS+1}',
                            (float(row[key]) for row in rows[offset:offset+perf.ROUNDS]))
