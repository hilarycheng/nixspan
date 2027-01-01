"""Silent standalone test entry points. Preserve subprocess protocols and bounded errors."""
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import tempfile
import traceback


def failure(script, error, log):
    if isinstance(error, SystemExit):
        code = int(error.code) if isinstance(error.code, int) else 1
        reason = '' if isinstance(error.code, int) else str(error.code)
    else:
        code = 1
        if isinstance(error, subprocess.CalledProcessError):
            reason = f'child exit {error.returncode}'
        elif isinstance(error, subprocess.TimeoutExpired):
            reason = f'TIMEOUT {error.timeout}s'
        else:
            reason = f'{type(error).__name__}: {error}'
    frames = [f'{Path(f.filename).name}:{f.lineno}' for f in traceback.extract_tb(error.__traceback__)
              if f.filename != __file__ and not f.filename.startswith('<')]
    if not reason or isinstance(error, subprocess.CalledProcessError):
        log.seek(max(0, log.tell() - 8192))
        lines = log.read().decode(errors='replace').splitlines()
        detail = next((s for s in reversed(lines) if re.search(r'Error:|Exception:|^ERROR |^FAIL:|: error:', s)), '')
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            text = error.stderr
            if isinstance(text, bytes):
                text = text.decode(errors='replace')
            detail = next((line for line in text.splitlines() if line.startswith('ERROR ')), detail)
        reason += ' ' + detail
        if any('File "' in line for line in lines):
            frames = [f'{Path(path).name}:{n}' for path, n in re.findall(
                r'File "([^"]+)", line (\d+)', '\n'.join(lines))]
    where = ' > '.join(frames[-3:]) or script.name
    reason = ' '.join(reason.split())
    return code, f'ERROR {where} exit {code} {reason[:480]}'.rstrip()


def run(filename):
    script = Path(filename).resolve()
    # run_path does not add the script directory on embedded Python.
    tests = Path(__file__).resolve().parent
    paths = [script.parent]
    if script.parent != tests:
        paths.append(tests)
    if script.parent == tests / 'lifecycle':
        paths.extend((tests.parent / 'tools/packages', tests.parent / 'tools/cross'))
    sys.path[:0] = [str(path) for path in paths]
    build = Path('build').resolve()
    # Native children only accept write-only output handles. Read failures separately.
    with tempfile.TemporaryDirectory(prefix='nx-test-') as tmp, (Path(tmp) / 'output').open('wb') as log:
        scratch = Path(tmp)
        os.environ['NX_TEST_SCRATCH'] = tmp
        if script.name not in ('access-report.py', 'effective-report.py'):
            os.environ.setdefault('NX_PROFILE_DIR', tmp)
        standalone = 'NX_PERF_FILE' not in os.environ
        metrics = scratch / 'metrics.jsonl'
        if standalone:
            os.environ['NX_PERF_FILE'] = str(metrics)
        sys.stdout.flush()
        sys.stderr.flush()
        with os.fdopen(os.dup(1), 'w', encoding='ascii') as events, os.fdopen(os.dup(2), 'wb') as err:
            sys.nx_events = events
            os.dup2(log.fileno(), 1)
            os.dup2(log.fileno(), 2)
            try:
                try:
                    runpy.run_path(str(script), init_globals={'_nx_quiet': True}, run_name='__main__')
                except SystemExit as error:
                    if error.code not in (None, 0):
                        raise
                if standalone and metrics.is_file():
                    build.mkdir(exist_ok=True)
                    with metrics.open('rb') as src, (build/'performance.jsonl').open('ab') as dest:
                        shutil.copyfileobj(src, dest)
            except BaseException as error:
                sys.stdout.flush()
                sys.stderr.flush()
                with open(log.name, 'rb') as reader:
                    reader.seek(0, os.SEEK_END)
                    code, message = failure(script, error, reader)
                err.write((message + '\n').encode(errors='replace'))
                raise SystemExit(code) from None
            finally:
                sys.stdout.flush()
                sys.stderr.flush()
                os.dup2(events.fileno(), 1)
                os.dup2(err.fileno(), 2)
                del sys.nx_events
    raise SystemExit(0)
