if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import ctypes
import os
import re
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parents[2]
lab = root / sys.argv[1]
if (not __debug__ or ctypes.windll.shell32.IsUserAnAdmin() or Path.cwd() != root
        or lab.parent != root/'build' or not lab.name.startswith(('shared.', 'pooltest-'))):
    raise SystemExit('Expected an isolated non-elevated build')


def check(p):
    if p.resolve(strict=True) != p or (p.is_file() and p.stat().st_nlink != 1):
        raise ValueError(p)
    return p


bin_dir = check(lab/'bin')
home = check(lab/'home')
case = Path(tempfile.mkdtemp(dir=check(lab/'tmp'), prefix='tools-'))
env = {k: v for k, v in os.environ.items() if k.upper() in
       ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
env.update(PATH='/bin', TERM='xterm-256color', TMP=str(case), TEMP=str(case), NIXSPAN_POOL_TRACE='1')


def launch(tool, *args):
    return subprocess.run([check(bin_dir/(tool+'.exe')), *args], cwd=case, env=env,
                          stdin=subprocess.DEVNULL, capture_output=True, timeout=30,
                          creationflags=subprocess.CREATE_NO_WINDOW)


def fish(command, expected=0):
    r = launch('fish', '-N', '-P', '-c', command)
    assert r.returncode == expected, (command, r.returncode, r.stderr[:400])
    return r


def status():
    p = launch('nxpool', 'status')
    assert p.returncode == 0, p.stderr
    return dict((k, int(v)) for k, v in (item.split('=') for item in p.stdout.decode().split()))


assert launch('nxpool', 'status').returncode == 125
# Keep one shell alive so short-lived shells share the counters.
owner = subprocess.Popen([check(bin_dir/'fish.exe'), '-N', '-P', '-c',
                          'echo ready > owner.ready; read -l done'],
                         cwd=case, env=env, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                         creationflags=subprocess.CREATE_NO_WINDOW)
try:
    deadline = time.monotonic() + 10
    while not (case/'owner.ready').exists():
        if owner.poll() is not None or time.monotonic() >= deadline:
            raise RuntimeError('Could not start the shared shell')
        time.sleep(.02)
    assert fish('echo started').stdout.strip() == b'started'
    assert status()['leased'] == 0
    r = fish('set -lx NIXSPAN_FIXTURE "two words"; command printenv NIXSPAN_FIXTURE; '
             'command echo "\u9999\u6e2f" | command cat > payload; command cat payload; '
             'command mv payload renamed; command cmp renamed renamed; echo cmp=$status; '
             'command ls -lt; command date +%H:%M:%S; command false; echo $status')
    assert b'two words' in r.stdout and '\u9999\u6e2f'.encode() in r.stdout and b'renamed' in r.stdout
    assert b'cmp=0' in r.stdout and not (case/'payload').exists()
    assert re.search(rb'\d\d:\d\d:\d\d\r?\n1\s*$', r.stdout), r.stdout
    rows = re.findall(rb'pool-tool (\S+) (\d+) (\d+)', r.stderr)
    assert [t for t, _, _ in rows] == b'printenv echo cat cat mv cmp ls date false'.split(), r.stderr
    assert len({server for _, server, _ in rows}) == 1
    assert status()['leased'] == len(rows)
    name = case.name
    created = []
    try:
        def add(suffix, source):
            path = bin_dir/(name+suffix)
            with path.open('xb') as f:
                created.append(path)
                f.write(check(bin_dir/source).read_bytes())
        add('.exe', 'echo.exe')
        add('.nx.dll', 'true.nx.dll')
        wrong = launch('fish', '-N', '-P', '-c', 'command '+name+' wrong')
        assert wrong.returncode and not wrong.stdout and status()['leased'] == len(rows)
        check(created.pop()).unlink()
        add('.nx.dll', 'echo.nx.dll')
        assert fish('command '+name+' valid').stdout.strip() == b'valid'
        assert status()['leased'] == len(rows)+1
    finally:
        for path in created:
            for attempt in range(50):
                try:
                    check(path).unlink()
                    break
                except PermissionError:
                    if attempt == 49:
                        raise
                    time.sleep(.05)
    if (bin_dir/'bash.nx.dll').is_file():
        before = status()['leased']
        b = launch('bash', '-c', '/bin/echo b | /bin/cat; /bin/date +%H:%M:%S')
        assert b.returncode == 0 and b.stdout.startswith(b'b\n'), (b.returncode, b.stdout, b.stderr)
        assert status()['leased'] == before+3
    listing = fish('command ps -eo pid,ppid,comm')
    server, worker = re.search(rb'pool-tool ps (\d+) (\d+)', listing.stderr).groups()
    rows = {pid: (parent, name) for pid, parent, name in
            (line.split() for line in listing.stdout.splitlines()[1:])}
    assert rows[server][1] == b'nxpool' and rows[worker][1] == b'ps'
    assert rows[str(owner.pid).encode()][1] == b'fish'
    assert str(os.getpid()).encode() not in rows
    assert b'%CPU %MEM' in fish('command ps aux | command cat').stdout
    assert b'Usage:' in fish('command ps -z', 1).stderr
    reset = fish('command reset > redirected', 1)
    assert b'not a terminal' in reset.stderr and not (case/'redirected').read_bytes()
finally:
    try:
        owner.communicate(b'done\n', timeout=10)
    except subprocess.TimeoutExpired:
        owner.kill()
        owner.wait()
        raise
    for attempt in range(40):
        if launch('nxpool', 'status').returncode == 125:
            break
        time.sleep(.1)
    else:
        launch('nxpool', 'stop')
        raise AssertionError('test daemon did not stop')
