if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import argparse
import ctypes
import json
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
from statistics import median, mean
import subprocess

sys.dont_write_bytecode = True
from measure import ROOT, fixture

SIZES = (0, 1, 4, 16, 64)


def metrics(row):
    times = row['latency_ms']
    n = len(times)
    refill = row.get('refill_ms')
    cpu = row['active_parent_ms'] + row['active_children_ms']
    return dict(
        child_commit_mib=row['child_commit']/2**20,
        child_ws_mib=row['child_ws']/2**20,
        parent_commit_mib=row['parent_commit_delta']/2**20,
        parent_ws_mib=row['parent_ws_delta']/2**20,
        parent_handles=row['parent_handles_delta'], child_handles=row['child_handles'],
        fill_ms=row['fill_ms'], fill_cpu_ms=row['fill_parent_ms'],
        idle_child_cycles=row['idle_children_cycles'], idle_parent_cycles=row['idle_parent_cycles'],
        idle_cpu_ms=row['idle_children_ms'] + row['idle_parent_ms'],
        cpu_ms_110=cpu, cpu_one_core_pct=100*cpu/row['restored_ms'],
        mcycles_per_command=(row['active_parent_cycles'] + row['active_children_cycles'])/n/1e6,
        first_ms=times[0], first_11_ms=sum(times[:11]),
        batch_ms=median(sum(times[i:i+11]) for i in range(0,n,11)),
        mean_ms=mean(times), p50_ms=median(times), p95_ms=sorted(times)[(95*n-1)//100],
        active_ms=row['active_ms'], restored_ms=row['restored_ms'], drain_ms=row['drain_ms'],
        cold_ms=row['fill_ms']+row['active_ms'],
        misses=row['misses'], blocked_ms=sum(row.get('blocked_ms', [])),
        refill_ms=mean(refill) if refill else 0, refill_per_sec=1000/mean(refill) if refill else 0)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('lab', type=Path)
    p.add_argument('--rounds', type=int, choices=range(1, 100), default=perf.ROUNDS)
    args = p.parse_args()
    if os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin():
        raise SystemExit('Requires an ordinary Windows user')
    lab = args.lab.resolve(strict=True)
    if lab.parent != ROOT/'build' or not lab.name.startswith('precreate.'):
        raise SystemExit('Use the output of llvm.cmd precreate')
    env = {k:v for k,v in os.environ.items() if k.upper() in
           ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_TERMINAL_PROMPT='0', GIT_OPTIONAL_LOCKS='0',
               LC_ALL='C.UTF-8', TERM='xterm-256color')
    cwd, env = fixture(lab, env)
    results = {}
    for r in range(-perf.WARMUP, args.rounds):
        order = [SIZES[(r*2+i)%len(SIZES)] for i in range(len(SIZES))]
        for i,depth in enumerate(order):
            for work in (('empty','git') if (i+r)%2==0 else ('git','empty')):
                run = subprocess.run([lab/'bin/precreate.exe', work, str(depth)], cwd=cwd,
                                     env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=True)
                row = json.loads(run.stdout)
                if (row['count'] != 110 or row['work'] != work or row['depth'] != depth or
                    len(row['latency_ms']) != 110 or row['rid'] != 8192 or
                    row['handles_before'] != row['handles_after'] or
                    abs(sum(row['latency_ms'])-row['active_ms']) > 5 or
                    len(row.get('refill_ms', [])) != (110 if depth else 0)):
                    raise ValueError('Incomplete benchmark')
                if r < 0:
                    continue
                key = f'{work}-{depth}'
                data = metrics(row)
                results.setdefault(key, []).append(data)
    for key, values in results.items():
        for metric in values[0]:
            perf.series(f'precreate {key} {metric}', (row[metric] for row in values), args.rounds)


if __name__ == '__main__':
    main()
