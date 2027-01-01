"""Bounded messages from the serial Windows acceptance job."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import json
import os
import re
from pathlib import Path
import subprocess as sp
import sys
import threading
import time

PREFIX = 'NX-ACCEPT '
REPORT = Path('build/acceptance.jsonl')


class ChildFailure(RuntimeError):
    pass


def short(error):
    if isinstance(error, ChildFailure):
        return str(error)
    if isinstance(error, sp.TimeoutExpired):
        return f'TIMEOUT {error.timeout}s'
    if isinstance(error, sp.CalledProcessError):
        return f'{Path(str(error.cmd[2] if len(error.cmd) > 2 else error.cmd[0])).name} exit {error.returncode}'
    if isinstance(error, BaseExceptionGroup):
        return ' | '.join(short(e) for e in error.exceptions[:3])[:180]
    frame = error.__traceback__
    while frame and frame.tb_next:
        frame = frame.tb_next
    where = f'{Path(frame.tb_frame.f_code.co_filename).name}:{frame.tb_lineno}' if frame else ''
    reason = str(error).splitlines() if error.args and isinstance(error.args[0], str) else []
    return f'{where} {type(error).__name__} {(reason or [""])[0][:120]}'.strip()


def emit(kind, label, detail=''):
    if os.environ.get('NIXSPAN_ACCEPTANCE') == '1':
        print(PREFIX + json.dumps([kind, label, detail]), file=getattr(sys, 'nx_events', sys.stdout), flush=True)


def record(label, **data):
    if os.environ.get('NIXSPAN_ACCEPTANCE') != '1':
        sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
        import perf
        if 'benchmark' in data:
            perf.save(label, data['benchmark'])
        for unit in ('ms', 'mib'):
            if unit in data:
                perf.save(f'{label} {unit}', perf.describe(data[unit]))
        return
    with REPORT.open('a', encoding='ascii') as stream:
        print(json.dumps(dict(label=label, **data)), file=stream)


def attempt(errors, label, function, *args, **kwargs):
    emit('START', label)
    start = time.monotonic()
    before = len(errors)
    try:
        function(*args, **kwargs)
    except Exception as error:
        errors.append(error)
        emit('ERROR', label, short(error))
    else:
        emit('DONE' if before == len(errors) else 'ERROR', label)
    finally:
        record(label, seconds=round(time.monotonic() - start, 3))


def child(script, *args, timeout=600):
    """Kill the Windows process tree before continuing with independent cases."""
    with sp.Popen([sys.executable, '-B', script, *args], stdin=sp.DEVNULL,
                  stdout=sp.DEVNULL, stderr=sp.PIPE) as proc:
        try:
            _, err = proc.communicate(timeout=timeout)
        except sp.TimeoutExpired:
            try:
                kill_tree(proc.pid)
            finally:
                if proc.poll() is None:
                    proc.kill()
            raise
        if proc.returncode:
            lines = err.decode(errors='replace').splitlines()
            frames = re.findall(r'File "([^"]+)", line (\d+)', '\n'.join(lines))
            where = ' > '.join(f'{Path(file).name}:{n}' for file, n in frames[-2:])
            detail = next((s for s in reversed(lines) if s.startswith('ERROR ') or re.match(r'^[\w.]+(?:Error|Exception)\b', s)), '')
            if detail.startswith('ERROR '):
                raise ChildFailure(detail.removeprefix('ERROR '))
            raise ChildFailure(f'{where or Path(script).name} exit {proc.returncode} {detail[:320]}')


def kill_tree(pid):
    sp.run(['taskkill.exe', '/PID', str(pid), '/T', '/F'], capture_output=True, timeout=15)


def watchdog(seconds, label):
    def expired():
        emit('ERROR', label, 'TIMEOUT')
        try:
            kill_tree(os.getpid())
        finally:
            os._exit(1)
    timer = threading.Timer(seconds, expired)
    timer.daemon = True
    timer.start()
    return timer


if __name__ == '__main__':
    # Supervise the split and SDK scripts even when the packaging shell is busy.
    try:
        child(Path(sys.argv[1]), *sys.argv[2:], timeout=900)
    except Exception as error:
        if os.environ.get('NIXSPAN_ACCEPTANCE') != '1':
            raise
        emit('ERROR', Path(sys.argv[1]).stem, short(error))
        raise SystemExit(1)
