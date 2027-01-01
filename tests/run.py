"""Run controller tests serially. Keep diagnostic output out of the summary."""
import argparse
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
from time import monotonic
import unittest

import release_rules
from packages import rules


def run_case(name, timeout):
    child = subprocess.Popen([sys.executable, '-B', 'tests/release_rules.py', name],
                             stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                             start_new_session=True)
    try:
        _, stderr = child.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(child.pid, signal.SIGKILL)
        child.wait()
        return 'TIMEOUT'
    if child.returncode:
        lines = stderr.decode(errors='replace').splitlines()
        return next((line[:160] for line in lines if 'Error:' in line or 'Exception:' in line),
                    f'exit {child.returncode}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--progress', action='store_true')
    parser.add_argument('--report', action='store_true')
    parser.add_argument('--memory', type=Path, metavar='PRIVATE_MIB.json')
    parser.add_argument('--compare', type=Path, metavar='PAIR.json')
    args = parser.parse_args()
    start = monotonic()
    errors = []
    stages = {'Unit': [], 'Boundary': [], 'Performance': [], 'Memory': []}
    for suite in unittest.defaultTestLoader.loadTestsFromModule(release_rules):
        for case in suite:
            cls, method = case.id().split('.')[-2:]
            stages.get(cls, stages['Unit']).append(f'{cls}.{method}')

    def status(message):
        if args.progress or args.report:
            print(message, flush=True)

    total = sum(map(len, stages.values()))
    ran = 0
    for index, (stage, cases) in enumerate(stages.items(), 1):
        status(f'{index}/{len(stages)} {stage}')
        before = len(errors)
        for case in cases:
            remaining = 600 - (monotonic() - start)
            if remaining <= 0:
                errors.append(f'TIMEOUT {total-ran} tests NOT RUN')
                break
            error = run_case(case, min(remaining, 10 if stage == 'Unit' else 30))
            ran += 1
            if error:
                errors.append(f'{case} {error}')
        if args.report and stage == 'Performance' and not args.compare:
            print('Linux/MINI NOT RUN')
        if args.report and stage == 'Memory' and not args.memory:
            print('Private memory NOT RUN')
        source = {'Performance': args.compare, 'Memory': args.memory}.get(stage)
        if source and monotonic() - start < 600:
            try:
                data = json.loads(source.read_bytes())
                if stage == 'Memory':
                    stats = rules.round_stats(data)
                    if args.report:
                        print('Private MiB', stats)
                    rules.growth(data, 'private MiB')
                else:
                    result = rules.compare_interactive(data.get('linux'), data.get('mini'))
                    if result.startswith('NOT'):
                        errors.append(f'Performance {result}')
                    if args.report:
                        for key in ('linux', 'mini'):
                            if data.get(key):
                                print(key, 'ms', rules.round_stats(data[key]['ms']))
                        print(result)
            except (OSError, ValueError, TypeError, KeyError, AttributeError) as exc:
                errors.append(f'{stage} {str(exc)[:160]}')
        status(('ERROR ' if len(errors) > before else 'DONE ') + stage)
        if monotonic() - start >= 600:
            if not errors or not errors[-1].startswith('TIMEOUT'):
                errors.append(f'TIMEOUT {total-ran} tests NOT RUN')
            break
    status(f'FINISH {ran}/{total} tests {monotonic()-start:.1f}s')
    if errors:
        print(f'FAIL {len(errors)}', *errors[:8], sep='\n', file=sys.stderr)
    return int(bool(errors))


if __name__ == '__main__':
    sys.exit(main())
