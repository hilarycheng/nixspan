"""Shared statistics for diagnostic benchmarks. No interactive latency threshold."""
import json
from math import isfinite
import os
from pathlib import Path
from statistics import mean, median

PROFILE = Path(os.environ.get('NX_PROFILE_DIR', 'build'))
WARMUP = 10
ROUNDS = 99
FIELDS = ('mean', 'median', 'low', 'high', 'p90', 'p95', 'p99')


def describe(values):
    data = sorted(values)
    if not data or not all(isfinite(x) for x in data):
        raise ValueError('Invalid benchmark samples')
    return dict(mean=mean(data), median=median(data), low=data[0], high=data[-1],
                **{f'p{p}': data[(len(data)*p-1)//100] for p in (90, 95, 99)})


def series(label, values, count=ROUNDS):
    data = list(values)
    if len(data) != count:
        raise ValueError(f'{label}: expected {count} measurements, got {len(data)}')
    stats = describe(data)
    save(label, stats)
    return stats


def save(label, stats):
    if set(stats) != set(FIELDS) or not all(isfinite(v) for v in stats.values()):
        raise ValueError(f'{label}: invalid statistics')
    report = os.environ.get('NX_PERF_FILE')
    if report:
        with Path(report).open('a', encoding='ascii') as stream:
            print(json.dumps(dict(label=label, benchmark=stats)), file=stream)
    return stats
