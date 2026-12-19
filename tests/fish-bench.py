"""Summarize complete paired output from llvm.cmd fish-bench on stdin."""
import argparse
from collections import defaultdict
from math import ceil, isfinite
from statistics import median
import sys

PHASES = ('plain', 'clean', 'dirty')
GROUPS = [(theme, engine) for theme in ('omf', 'light') for engine in ('nixspan', 'msys2')]


def summary(items):
    ordered = sorted(items)
    return f'{median(ordered):.2f}/{ordered[ceil(0.95 * len(items)) - 1]:.2f}'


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
    rows = []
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
            rows.append([theme, engine, phase, str(len(elapsed)), summary(elapsed),
                         *(summary(items) for items in memory.values())])
    print('P50/P95. Times in ms. Idle working set and private bytes in MiB.')
    print('theme engine phase n time fishWS fishPrivate consoleWS consolePrivate totalWS totalPrivate')
    for row in rows:
        print(*row)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runs', type=int, choices=range(1, 100), metavar='N', default=5)
    parser.add_argument('--repeat', type=int, choices=range(1, 100), metavar='N', default=3)
    args = parser.parse_args()
    report(sys.stdin, args.runs, args.repeat)
