"""Summarize complete paired output from llvm.cmd fish-bench on stdin."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

import argparse
from collections import defaultdict
from math import isfinite
import perf
import sys

PHASES = ('plain', 'clean', 'dirty')
GROUPS = [(theme, engine) for theme in ('omf', 'light') for engine in ('nixspan', 'msys2')]


def report(lines, rounds, repeat):
    times = defaultdict(list)
    samples = defaultdict(list)
    for line in lines:
        fields = line.split()
        if not fields or fields[0] not in ('mem', 'time'):
            continue
        event, engine, theme, index, phase, *values = fields
        key = theme, engine, int(index), phase
        if (theme, engine) not in GROUPS or not 1 <= key[2] <= rounds:
            raise ValueError(f'Unexpected run {key}')
        if event == 'time':
            us, = map(float, values)
            if phase not in (*PHASES, 'first') or not isfinite(us) or us <= 0:
                raise ValueError(f'Invalid timing {key}')
            times[key].append(us / 1000)
        else:
            name, ws, private = values
            if phase not in PHASES or name not in ('fish', 'console', 'helper') or min(int(ws), int(private)) <= 0:
                raise ValueError(f'Invalid memory sample {key}')
            samples[key].append((name, int(ws), int(private)))
    for theme, engine in GROUPS:
        for phase in ('first', *PHASES):
            elapsed = []
            memory = defaultdict(list)
            for index in range(1, rounds + 1):
                key = theme, engine, index, phase
                if len(times[key]) != (1 if phase == 'first' else repeat):
                    raise ValueError(f'Wrong sample count for {key}')
                elapsed.extend(times[key])
                if phase == 'first':
                    continue
                processes = samples[key]
                roles = [entry[0] for entry in processes]
                if roles.count('fish') != 1 or 'console' not in roles:
                    raise ValueError(f'Missing process in {key}')
                for role in ('fish', 'console', 'total'):
                    for item in (1, 2):
                        value = sum(p[item] for p in processes if role == 'total' or role == p[0])
                        memory[role, item].append(value / 2**20)
            label = f'Fish {theme} {engine} {phase}'
            n = rounds if phase == 'first' else rounds * repeat
            perf.series(label + ' ms', elapsed, n)
            for (role, item), values in memory.items():
                kind = 'working set' if item == 1 else 'private'
                perf.series(f'{label} {role} {kind} MiB', values, rounds)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runs', type=int, choices=range(1, 100), metavar='N', default=perf.ROUNDS)
    parser.add_argument('--repeat', type=int, choices=range(1, 100), metavar='N', default=1)
    args = parser.parse_args()
    report(sys.stdin, args.runs, args.repeat)
