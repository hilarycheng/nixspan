"""Run controller tests serially. Keep diagnostic output out of the summary."""
import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
from time import monotonic
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_rules
from packages import rules
from packages.acceptance_run import Acceptance, summary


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
        return next((line[:160] for line in lines if line.startswith('ERROR ') or 'Error:' in line or 'Exception:' in line),
                    f'exit {child.returncode}')


@contextmanager
def quiet_children():
    # Keep command output and inherited compiler streams off the console.
    with os.fdopen(os.dup(1), 'w', buffering=1) as visible, open(os.devnull, 'w') as sink:
        saved = os.dup(2)
        try:
            sys.stdout.flush()
            sys.stderr.flush()
            os.dup2(sink.fileno(), 1)
            os.dup2(sink.fileno(), 2)
            yield visible
        finally:
            sys.stdout.flush()
            sys.stderr.flush()
            os.dup2(visible.fileno(), 1)
            os.dup2(saved, 2)
            os.close(saved)


def main(argv=None, *, publish=False):
    parser = argparse.ArgumentParser()
    parser.add_argument('--progress', action='store_true')
    parser.add_argument('--report', action='store_true')
    parser.add_argument('--memory', type=Path, metavar='PRIVATE_MIB.json')
    parser.add_argument('--compare', type=Path, metavar='PAIR.json')
    parser.add_argument('--local', action='store_true', help='Only run controller tests')
    parser.add_argument('--timeout', type=int, default=21600, metavar='SECONDS')
    parser.add_argument('--baseline', type=Path, default=os.environ.get('NIXSPAN_LINUX_BASELINE'))
    args = parser.parse_args(argv)
    if args.timeout < 1 or (publish and args.local):
        parser.error('Invalid acceptance options')
    if args.compare or args.memory:
        args.local = True
    local_limit = min(600, args.timeout)
    start = monotonic()
    errors = []
    details = []
    stages = {'Unit': [], 'Boundary': [], 'Performance': [], 'Memory': []}
    for suite in unittest.defaultTestLoader.loadTestsFromModule(release_rules):
        for case in suite:
            cls, method = case.id().split('.')[-2:]
            stages.get(cls, stages['Unit']).append(f'{cls}.{method}')

    output = sys.stdout

    def status(message):
        if args.progress:
            print(message, file=output, flush=True)
        elif args.report:
            if message.startswith('DONE '):
                print(message[5:] + ' SUCCESS', file=output, flush=True)
            elif ' measurements in ' in message:
                print(message, file=output, flush=True)

    total = sum(map(len, stages.values()))
    ran = 0
    for index, (stage, cases) in enumerate(stages.items(), 1):
        status(f'Local {index}/{len(stages)} {stage}')
        before = len(errors)
        for case in cases:
            remaining = local_limit - (monotonic() - start)
            if remaining <= 0:
                errors.append(f'TIMEOUT {total-ran} tests NOT RUN')
                break
            error = run_case(case, min(remaining, 10 if stage == 'Unit' else 30))
            ran += 1
            if error:
                errors.append(f'{case} {error}')
        if args.local and args.report and stage == 'Performance' and not args.compare:
            print('Linux/MINI NOT RUN')
        if args.local and args.report and stage == 'Memory' and not args.memory:
            print('Private memory NOT RUN')
        source = {'Performance': args.compare, 'Memory': args.memory}.get(stage)
        if source and monotonic() - start < local_limit:
            try:
                data = json.loads(source.read_bytes())
                if stage == 'Memory':
                    stats = rules.round_stats(data)
                    details.append(('Private MiB', stats))
                    rules.growth(data, 'private MiB')
                else:
                    result = rules.compare_interactive(data.get('linux'), data.get('mini'))
                    if result.startswith('NOT'):
                        errors.append(f'Performance {result}')
                    for key in ('linux', 'mini'):
                        if data.get(key):
                            details.append((key + ' ms ' + result, rules.round_stats(data[key]['ms'])))
            except (OSError, ValueError, TypeError, KeyError, AttributeError) as exc:
                errors.append(f'{stage} {str(exc)[:160]}')
        status(('ERROR ' if len(errors) > before else 'DONE ') + stage)
        if monotonic() - start >= local_limit:
            if not errors or not errors[-1].startswith('TIMEOUT'):
                errors.append(f'TIMEOUT {total-ran} tests NOT RUN')
            break
    if details:
        path = Path('build/offline-summary.json')
        path.parent.mkdir(exist_ok=True)
        path.write_text(json.dumps(details, indent=2) + '\n', encoding='utf-8')
        if args.report:
            status(f'{len(details)} measurements in {path}')
    if not args.local:
        if monotonic() - start >= args.timeout:
            errors.append('MINI NOT RUN (timeout)')
        else:
            with quiet_children() as output:
                Acceptance(args, status, errors, start).execute(release_rules.release, publish)
            output = sys.stdout
    status(f'FINISH local={ran}/{total} errors={len(errors)} {monotonic()-start:.1f}s')
    if not args.local:
        report = Path('build/acceptance-errors.txt')
        if errors:
            report.parent.mkdir(exist_ok=True)
            report.write_text('\n'.join(errors) + '\n', encoding='utf-8')
        else:
            report.unlink(missing_ok=True)
    if errors:
        print(f'FAIL {len(errors)}', *errors[:8], sep='\n', file=sys.stderr)
    return int(bool(errors))


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Exception as error:
        sys.exit('ERROR ' + summary(error))
