"""Supervise one serial acceptance run on the Linux controller."""
import json
import os
import tempfile
from pathlib import Path
import signal
import subprocess as sp
import sys
import time

from . import rules

OPERATIONS = ('cd dirty', 'git status', 'cd ..')


def summary(error):
    if isinstance(error, (TimeoutError, sp.TimeoutExpired)):
        return 'TIMEOUT'
    if isinstance(error, sp.CalledProcessError):
        if error.stderr and isinstance(error.stderr, bytes) and error.stderr.startswith(b'ERROR '):
            return error.stderr.decode(errors='replace').splitlines()[0][:180]
        return f'{Path(error.cmd[0]).name} exit {error.returncode}'
    return ' '.join(str(error).split())[:160] or type(error).__name__


class Acceptance:
    def __init__(self, args, status, errors, start):
        self.args, self.status, self.errors = args, status, errors
        self.deadline = start + args.timeout
        self.stage = 'Preflight'
        self.details = []
        self.baselines = {}
        self.active_build = ''
        self.install = ''
        self.phase = ''
        self.report = Path('build/acceptance.jsonl')

    def remaining(self, limit):
        # Leave enough time to remove the isolated remote workspace.
        seconds = min(limit, int(self.deadline - time.monotonic()) - 135)
        if seconds < 1:
            raise TimeoutError()
        return seconds

    def begin(self, name):
        self.stage = name
        self.status(name)

    def baseline(self):
        self.begin('Linux baseline')
        try:
            if self.args.baseline:
                raw = self.args.baseline.read_bytes()
            else:
                with tempfile.TemporaryDirectory() as tmp:
                    path = Path(tmp) / 'baseline.json'
                    sp.run([sys.executable, '-B', 'tests/linux_prompt.py', '--output', path],
                           check=True, timeout=self.remaining(180), stderr=sp.PIPE)
                    raw = path.read_bytes()
            data = json.loads(raw)
            rules.require(isinstance(data, dict) and set(data) == set(OPERATIONS),
                          'NOT VALIDATED (expected three Linux operations)')
            for key, run in data.items():
                rules.require(isinstance(run, dict) and run.get('operation') == key and
                              run.get('os') == 'Linux' and run.get('lightweight') is True
                              and run.get('validated') is True, f'{key} NOT VALIDATED')
                rules.round_stats(run['ms'])
            self.baselines = data
            self.report.parent.mkdir(exist_ok=True)
            self.status('DONE Linux baseline')
        except (OSError, ValueError, TypeError, KeyError, sp.SubprocessError) as error:
            if isinstance(error, TimeoutError):
                raise
            self.errors.append('Linux baseline ' + summary(error))
            self.status('ERROR Linux baseline')

    def linux_performance(self):
        with tempfile.TemporaryDirectory() as tmp:
            self._linux_performance(Path(tmp) / 'measurements.jsonl')

    def _linux_performance(self, report):
        self.begin('Linux benchmarks')
        budget = self.remaining(900)
        with sp.Popen([sys.executable, '-B', 'tests/performance.py'],
                      env=dict(os.environ, NX_LINUX_REPORT=str(report)),
                      stdout=sp.DEVNULL, stderr=sp.PIPE) as result:
            try:
                _, errors = result.communicate(timeout=budget)
            except sp.TimeoutExpired:
                self.errors.append(f'Linux benchmarks TIMEOUT {budget}s')
                self.status('ERROR Linux benchmarks')
                return
            finally:
                if result.poll() is None:
                    result.terminate()
                    try:
                        result.wait(timeout=3)
                    except sp.TimeoutExpired:
                        result.kill()
        if result.returncode:
            reasons = errors.decode(errors='replace').splitlines()
            self.errors.extend(line[:160] for line in reasons[:7] or ['Linux benchmarks failed'])
        if not report.exists() or not report.stat().st_size:
            self.errors.append('Linux benchmarks NOT RUN')
        else:
            for line in report.read_bytes().splitlines():
                row = json.loads(line)
                self.details.append((row['label'], row['benchmark']))
        self.status(('ERROR' if result.returncode else 'DONE') + ' Linux benchmarks')

    def event(self, line):
        if not line.startswith(b'NX-ACCEPT '):
            return
        try:
            state, name, reason = json.loads(line[10:])
        except (ValueError, TypeError):
            return
        if not all(isinstance(v, str) for v in (state, name, reason)):
            return
        name = ' '.join(name.split())[:64]
        if state == 'BUILD':
            self.active_build = name
            return
        if state in ('SUCCESS', 'FAILED'):
            self.active_build = ''
            package = 'AWK' if name == 'gawk' else name
            self.status(f'{package} {state}')
            if state == 'FAILED':
                self.errors.append(f'{package} FAILED {" ".join(reason.split())[:320]}')
            return
        if state == 'START' and name in ('Clean install', 'Upgrade'):
            self.phase = name + ' '
        if state == 'ERROR' and reason:
            if name != 'Runtime' or not any(e.startswith('Runtime ') for e in self.errors):
                detail = ' '.join(reason.split())
                label = name if name == self.phase.strip() else self.phase + name
                self.errors.append(f'{label} {detail[:640]}')
        if name not in ('Benchmarks', 'Runtime', 'Split packages and SDK', 'Clean install', 'Upgrade',
                        'fish_sessions.check', '__main__.lightweight', 'fish stress', 'zsh stress',
                        'fish memory', 'zsh memory', '__main__.maven'):
            return
        name = name.replace('__main__.', '').replace('fish_sessions.check', 'Ten Fish sessions')
        if state == 'START':
            self.begin(name)
        elif state in ('DONE', 'ERROR'):
            self.status(f'{state} {name}')

    def stream(self, command, payload=None):
        # Consume the build stream without retaining normal compiler or test output.
        with sp.Popen(command, stdin=sp.PIPE if payload is not None else sp.DEVNULL,
                      stdout=sp.PIPE, stderr=sp.STDOUT) as process:
            try:
                if payload is not None:
                    process.stdin.write(payload)
                    process.stdin.close()
                before = len(self.errors)
                tail = last = ''
                while line := process.stdout.readline(16384):
                    if line.startswith(b'NX-ACCEPT '):
                        self.event(line)
                    elif line.strip():
                        last = ' '.join(line.decode(errors='replace').split())[:140]
                        if b'error' in line.lower() or b'failed' in line.lower():
                            tail = last
                if process.wait():
                    if len(self.errors) > before:
                        raise RuntimeError('Acceptance incomplete')
                    stage = self.active_build or 'MINI'
                    reason = tail or last or 'no diagnostic received'
                    raise RuntimeError(f'{stage} exit {process.returncode} {reason}')
            finally:
                if process.poll() is None:
                    process.kill()

    def validate(self, raw, build):
        self.report.parent.mkdir(exist_ok=True)
        self.begin('Performance and memory validation')
        seen = set()
        memory = set()
        mode = 'Clean install'
        required = {(mode, op) for op in OPERATIONS}
        for line in raw.splitlines():
            row = json.loads(line)
            if 'installation' in row:
                self.install = row['installation']
                continue
            label = row['label']
            name = f'{self.install} {label}'
            try:
                if 'benchmark' in row:
                    stats = row['benchmark']
                    rules.require(set(stats) == {'mean','median','low','high','p90','p95','p99'},
                                  'Incomplete benchmark statistics')
                    self.details.append((label, stats))
                elif 'interactive' in row:
                    mini = row['interactive']
                    key = self.install, label
                    rules.require(key in required and key not in seen and mini['operation'] == label
                                  and mini['build'].endswith('/' + build) and mini['lightweight'] is True,
                                  'Unexpected or duplicate MINI measurement')
                    seen.add(key)
                    linux = self.baselines.get(label)
                    if linux:
                        self.details.append((name + ' Linux ms', rules.round_stats(linux['ms'])))
                    stats = rules.round_stats(mini['ms'])
                    try:
                        result = rules.compare_interactive(linux, mini)
                    except ValueError:
                        self.details.append((name + ' MINI ms FAIL', stats))
                        raise
                    if result.startswith('NOT') and self.baselines:
                        keys = ('operation', 'lightweight', 'git', 'shell', 'path', 'fixture', 'prompt')
                        mismatch = ', '.join(k for k in keys if linux.get(k) != mini.get(k))
                        self.errors.append(f'{name} {result} ({mismatch or "incomplete metadata"})')
                    self.details.append((name + ' MINI ms ' + result, stats))
                elif 'mib' in row:
                    rules.require(self.install != 'Upgrade', 'Unexpected upgrade memory sample')
                    values = row['mib']
                    memory.add((self.install, label))
                    self.details.append((name + ' MiB', rules.round_stats(values)))
                    rules.growth(values, name)
                elif 'ms' in row:
                    self.details.append((name + ' ms INFO', rules.round_stats(row['ms'])))
                elif 'seconds' in row and 'git ' in label:
                    self.details.append((name + ' seconds INFO', row['seconds']))
            except (ValueError, TypeError, KeyError) as error:
                self.errors.append(f'{name} {summary(error)}')
        for _, op in sorted(required - seen):
            self.errors.append(f'{mode} {op} NOT RUN')
        for label in ['pool', 'host'] + [f'{kind} {i}' for kind in ('session', 'interpreter') for i in range(10)]:
            if (mode, f'Fish {label}') not in memory:
                self.errors.append(f'{mode} Fish {label} memory NOT RUN')
        for shell in rules.SHELLS:
            for name in ('switch shell', 'switch pool', 'switch host',
                         'cd ..; and cd dirty', 'git status >/dev/null'):
                if (mode, f'{shell} {name}') not in memory:
                    self.errors.append(f'{mode} {shell} {name} memory NOT RUN')

    def execute(self, release, publish):
        def expired(*_):
            raise TimeoutError('Acceptance deadline')
        original = signal.signal(signal.SIGALRM, expired)
        signal.setitimer(signal.ITIMER_REAL, max(.01, self.deadline - time.monotonic() - 125))
        try:
            self.begin('Preflight')
            release.build(publish=publish, monitor=self)
        except Exception as error:
            self.status('ERROR ' + self.stage)
            if not self.errors or str(error) != 'Acceptance incomplete':
                self.errors.append(f'{self.stage} {summary(error)}')
        finally:
            signal.setitimer(signal.ITIMER_REAL, 0)
            signal.signal(signal.SIGALRM, original)
        if self.details:
            path = self.report.with_name('acceptance-summary.json')
            path.write_text(json.dumps(self.details, indent=2) + '\n', encoding='utf-8')
            if self.args.report:
                self.status(f'{len(self.details)} measurements in {path}')
