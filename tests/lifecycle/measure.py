if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import argparse
import ctypes
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import subprocess
import tempfile
import threading
import time

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
os.environ.setdefault('NIXSPAN_LIBDIR', '.')
sys.path.insert(0, str(ROOT / 'ports/git/2.56.1'))
from probe import QUERIES

WIN = os.name == 'nt'
EXE = '.exe' if WIN else ''
COMMANDS = ['nxempty'] + ['git ' + q for q in QUERIES]
EXPECTED = [0, 0, 0, 0, 0, 1, 0, 128, 0, 0, 0, 0]
WARM = perf.WARMUP


def direct(lab, env):
    here = lab / 'direct'
    result = subprocess.run([here / ('driver' + EXE)], cwd=here, env=env, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError((result.returncode, result.stderr))
    freq, *rows = result.stdout.splitlines()
    records = {}
    for row in rows:
        name, i, *spans = row.split(',')
        data = records.setdefault(name, [])
        if len(data) != int(i) or len(spans) != 5 or min(map(int, spans)) < 0:
            raise ValueError(row)
        values = [int(v)*1000/int(freq) for v in spans]
        data.append(dict(zip(['parameters', 'create', 'verify', 'run_wait', 'close', 'total'],
                             values + [sum(values[:4])])))
    if len(records) != (3 if WIN else 2) or any(len(v) != perf.ROUNDS for v in records.values()):
        raise ValueError('Incomplete direct benchmark')
    return records


def fixture(root, env):
    folder = Path(tempfile.mkdtemp(dir=root, prefix='case-'))
    repo = folder/'repo'
    repo.mkdir()
    home = folder/'home'
    home.mkdir()
    e = dict(env, HOME=str(home), GIT_CEILING_DIRECTORIES=str(folder))
    if WIN:
        ref = ROOT / 'build/clang/interop/git/ucrt64/bin/git.exe'
        e.update(TMP=str(home), TEMP=str(home), PATH=os.pathsep.join(
            [str(ref.parent), str(Path(os.environ['SYSTEMROOT'])/'System32')]))
    else:
        ref = Path('/usr/bin/git')
    def git(*args):
        subprocess.run([ref, *args], cwd=repo, env=e, stdin=subprocess.DEVNULL, check=True, capture_output=True)
    git('init', '-q', '-b', 'nxbranch')
    for k,v in [('user.name','Fixture'),('user.email','fixture@example.invalid'),('core.autocrlf','false'),
                ('init.defaultBranch','main'),('bash.showDirtyState','true')]:
        git('config', k, v)
    for i in range(32):
        (repo/f'entry{i}').write_bytes(b'one\n')
    git('add','.')
    git('commit','-qm','base')
    git('branch','base')
    git('branch','--set-upstream-to=base','nxbranch')
    return repo, dict(e, PATH='/bin' if WIN else str(root/'bin')+':/usr/bin:/bin')


def fish(root, cwd, env, rounds):
    lines = ['echo START']
    schedule = []
    for r in range(-WARM,rounds):
        order = list(range(len(COMMANDS)))
        shift = r % len(order)
        for index in order[shift:] + order[:shift]:
            cmd = ' '.join("'" + s + "'" for s in COMMANDS[index].split())
            lines.extend(['command '+cmd+' >/dev/null 2>/dev/null','echo RC$status'])
            schedule.append((r,index))
    lines.extend(['command nxempty >/dev/null 2>/dev/null', 'echo RC$status'])
    schedule.append((-1, 0))
    script = cwd.parent / ('run-' + str(rounds) + '.fish')
    script.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    process = subprocess.Popen([root/'bin'/('fish'+EXE), '-N', '-P', '../'+script.name],
                               cwd=cwd,env=env,
                               stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
    process.stdin.close()
    errors = []
    reader = threading.Thread(target=lambda: errors.extend(process.stderr))
    reader.start()
    readout = [(time.perf_counter_ns(),s.strip()) for s in process.stdout]
    rc = process.wait()
    reader.join()
    process.stdout.close()
    process.stderr.close()
    if rc or len(readout) != len(schedule)+1 or readout[0][1] != b'START' or errors:
        raise RuntimeError((rc,len(readout),len(errors),errors[:2]))
    records = []
    for n,(r,index) in enumerate(schedule):
        stop, line = readout[n+1]
        if line != f'RC{EXPECTED[index]}'.encode():
            raise ValueError((COMMANDS[index],line,errors[n:n+1]))
        if r>=0:
            records.append(dict(round=r, command=COMMANDS[index], wall=(stop-readout[n][0])/1e6))
    return records


def main():
    arg = argparse.ArgumentParser()
    arg.add_argument('lab',type=Path)
    arg.add_argument('--rounds',type=int,default=99)
    args = arg.parse_args()
    elevated = ctypes.windll.shell32.IsUserAnAdmin() if WIN else os.geteuid()==0
    if elevated or not 3<=args.rounds<=99:
        raise SystemExit('Use an ordinary user and 3 to 99 rounds')
    lab = args.lab.resolve(strict=True)
    env = {k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC','USER')}
    env.update(PATH='/usr/bin:/bin',GIT_CONFIG_NOSYSTEM='1',GIT_TERMINAL_PROMPT='0',
               GIT_OPTIONAL_LOCKS='0',LC_ALL='C.UTF-8',TERM='xterm-256color')
    rows = direct(lab,env)
    for name in rows:
        for metric in rows[name][0]:
            perf.series(f'direct {name} {metric} ms', (r[metric] for r in rows[name]))
    root = lab/'control'
    name = 'control'
    values = fish(root, *fixture(root, env), args.rounds)
    totals = [0.0] * args.rounds
    for item in values:
        if item['command'] != 'nxempty':
            totals[item['round']] += item['wall']
    perf.series(name + ' batch ms', totals, args.rounds)
    for cmd in COMMANDS:
        items = [v for v in values if v['command'] == cmd]
        for key in items[0]:
            if key not in ('round', 'command'):
                perf.series(f'{name} {cmd} {key}', (v[key] for v in items), args.rounds)


if __name__=='__main__':
    main()
