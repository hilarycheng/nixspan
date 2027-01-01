if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import concurrent.futures
import ctypes
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import statistics
import subprocess
import time
from measure import fixture

root = Path(__file__).resolve().parents[2]
lab = root / sys.argv[1]
if (not __debug__ or ctypes.windll.shell32.IsUserAnAdmin() or Path.cwd() != root
        or lab.parent != root/'build' or not lab.name.startswith('shared.')):
    raise SystemExit('Use an ordinary Windows account and a private shared pool build')
exe = lab/'bin/nxpool.exe'
for p in [lab, lab/'home', lab/'tmp', exe, lab/'bin/nxworker.exe', lab/'bin/git.exe', lab/'bin/git.nx.dll']:
    if p.resolve(strict=True) != p or (p.is_file() and p.stat().st_nlink != 1):
        raise ValueError(p)
env = {k: v for k, v in os.environ.items() if k.upper() in (
    'SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
env.update(TEMP=str(lab/'tmp'), TMP=str(lab/'tmp'), GIT_CONFIG_NOSYSTEM='1',
           GIT_CONFIG_GLOBAL='NUL', GIT_OPTIONAL_LOCKS='0', GIT_TERMINAL_PROMPT='0', LC_ALL='C.UTF-8')
repo, _ = fixture(lab/'home', env)
other, _ = fixture(lab/'home', env)
sub = other/'two words'
sub.mkdir()
(other/'entry0').write_bytes(b'changed\n')
flags = subprocess.CREATE_NO_WINDOW


def cli(*args, cwd=repo, expected=0):
    r = subprocess.run([exe, *args], cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                       capture_output=True, timeout=10, creationflags=flags)
    assert r.returncode == expected, (args, r.returncode, r.stderr, r.stdout)
    return r


def status():
    return {k: int(v) for k, v in [s.split('=') for s in cli('status').stdout.decode().split()]}


def wait_ready(child, depth):
    end = time.monotonic() + 14
    while child.poll() is None and time.monotonic() < end:
        s = status()
        if s['ready'] == depth and not s['starting'] and not s['running']:
            assert s['capacity'] == depth and s['private_kib'] > 0
            return s
        time.sleep(.04)
    raise RuntimeError('pool failed to fill')


def prompt(path):
    start = time.perf_counter_ns()
    r = cli('prompt', '--timing', cwd=path)
    total = (time.perf_counter_ns()-start)/1e6
    b = r.stdout
    codes = [0, 0, int(path == other), 0, 1, 0, 128, 0, 0, 0, 0]
    for i, code in enumerate(codes):
        hdr, b = b.split(b'\n', 1)
        seq, rc, n = map(int, hdr.split())
        assert (seq, rc) == (i, code) and 0 <= n <= len(b), (path, i, hdr, b)
        if i == 7:
            assert b[:n] == b'nxbranch\n'
        if i == 10:
            assert b[:n] == f'/home/{path.parent.name}/repo\n'.encode()
        b = b[n:]
    assert not b and r.stderr.startswith(b'elapsed_us=')
    return int(r.stderr.split(b'=')[1])/1000, total


def check(depth):
    child = subprocess.Popen([exe, 'serve', str(depth)], cwd=lab/'home', env=env,
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, creationflags=flags)
    try:
        time.sleep(.25)
        s = wait_ready(child, depth)
        assert s['created'] == depth and s['errors'] == 0, s
        print('idle', s, flush=True)
        if depth == 16:
            cli('serve', '1', expected=125)
            cli('git', 'status', expected=125)
            time.sleep(5.4)
            assert status()['created'] == depth
        measurements = []
        for i in range(-perf.WARMUP, perf.ROUNDS):
            a, b = prompt(repo)
            n = wait_ready(child, depth)
            assert n['hits']-s['hits'] == 11 and n['waits'] == 0 and n['errors'] == 0, n
            assert n['created'] == s['created'] + 11 and n['refill_us'] > 0
            if i >= 0:
                measurements.append((a, b, n['refill_us']/1000))
            s = n
        for name, values in zip(('request', 'CLI', 'refill'), zip(*measurements)):
            perf.series(f'shared pool {depth} {name} ms', values)
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as threads:
            values = list(threads.map(lambda path: cli(
                'git', 'rev-parse', '--show-prefix', cwd=path).stdout, [repo, sub]*2))
            assert values == [b'\n', b'two words/\n']*2, values
        prompt(other)
        cli('git', 'rev-parse', '--git-dir', cwd=lab/'home', expected=125)
        s = wait_ready(child, depth)
        assert s['errors'] == 1 and s['hits']+s['waits'] == 93, s
        assert cli('git', 'symbolic-ref', '--quiet', '--short', 'HEAD').stdout == b'nxbranch\n'
        print('after', wait_ready(child, depth), flush=True)
        cli('stop')
        assert child.wait(timeout=10) == 0
    finally:
        if child.poll() is None:
            try:
                cli('stop')
                child.wait(timeout=10)
            except (subprocess.TimeoutExpired, AssertionError):
                if child.poll() is None:
                    child.kill()
        out, err = child.communicate(timeout=8)
        if out or err:
            print('server', child.returncode, out[:200], err[:250], flush=True)


for bad in ['0', '65', '4294967296']:
    cli('serve', bad, expected=125)
for size in [16, 64]:
    check(size)
    cli('status', expected=125)

def interrupt():
    child = subprocess.Popen([exe, 'serve', '4'], cwd=lab/'home', env=env,
                             stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.PIPE, creationflags=flags)
    try:
        wait_ready(child, 4)
        with subprocess.Popen([exe, 'prompt'], cwd=repo, env=env,
                              stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL, creationflags=flags) as client:
            start = time.monotonic()
            while time.monotonic()-start < 3 and client.poll() is None:
                if status()['hits']:
                    break
            if client.poll() is None:
                client.kill()
            client.wait(timeout=5)
        wait_ready(child, 4)
        assert cli('git', 'symbolic-ref', '--quiet', '--short', 'HEAD').stdout == b'nxbranch\n'
    finally:
        if child.poll() is None:
            child.kill()
        child.wait(timeout=8)
    cli('status', expected=125)


interrupt()
