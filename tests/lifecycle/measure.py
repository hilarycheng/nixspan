import argparse
import ctypes
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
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
PHASES = ['caller', 'image', 'mailbox', 'job', 'parameters', 'create', 'verify',
          'handles', 'monitor', 'resume_to_entry', 'fds', 'env', 'argv', 'git_init',
          'command_exit_handlers', 'exit_to_signal', 'wait_cleanup']
WARM = 10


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
    if len(records) != (3 if WIN else 2) or any(len(v) != 51 for v in records.values()):
        raise ValueError('Incomplete direct benchmark')
    return records


def decode(line, status, trace):
    tag, pid, code, freq, *times = line.split()
    if tag != b'LIFE' or int(pid) <= 0 or int(code) != status or len(times) != 22 or int(freq) <= 0:
        raise ValueError(line)
    ticks = [int(x) for x in times]
    points = ticks[:10] + (ticks[12:18] if trace else []) + ticks[10:12]
    labels = PHASES if trace else PHASES[:9]+['run_wait','wait_cleanup']
    if points[0] <= 0 or points != sorted(points):
        raise ValueError(('Missing or inverted lifecycle stamps', points))
    scale = 1000/int(freq)
    parts = dict(zip(labels, [(b-a)*scale for a,b in zip(points,points[1:])]))
    parts['prepare_to_wait']=(points[-1]-points[0])*scale
    if trace:
        parts.update(
                 acquire_ms=ticks[18]*scale, acquire_calls=ticks[19],
                 metadata_ms=ticks[20]*scale, metadata_calls=ticks[21])
    return parts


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


def fish(root, cwd, env, rounds, mode):
    measured = mode != 'control'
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
    script = cwd.parent / ('run-' + mode + '-' + str(rounds) + '.fish')
    script.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    shell = 'measured' if mode=='parent' else 'fish'
    process = subprocess.Popen([root/'bin'/(shell+EXE), '-N', '-P', '../'+script.name],
                               cwd=cwd,env=dict(env,NX_LIFE_SAMPLES=str(len(schedule))),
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
    if rc or len(readout) != len(schedule)+1 or readout[0][1] != b'START' or len(errors) != (len(schedule) if measured else 0):
        raise RuntimeError((rc,len(readout),len(errors),errors[:2]))
    records = []
    for n,(r,index) in enumerate(schedule):
        stop, line = readout[n+1]
        if line != f'RC{EXPECTED[index]}'.encode():
            raise ValueError((COMMANDS[index],line,errors[n:n+1]))
        row = decode(errors[n],EXPECTED[index],mode=='trace') if measured else {}
        if r>=0:
            row.update(round=r, command=COMMANDS[index], wall=(stop-readout[n][0])/1e6)
            records.append(row)
    return records


def describe(rows):
    values = sorted(rows)
    return dict(mean=statistics.mean(values), median=statistics.median(values),
                low=values[0], high=values[-1],
                **{f'p{p}': values[(len(values)*p-1)//100] for p in (90, 95, 99)})


def summarize(rows):
    return {key:describe(row[key] for row in rows) for key in rows[0] if key not in ('command','round')}


def main():
    arg = argparse.ArgumentParser()
    arg.add_argument('lab',type=Path)
    arg.add_argument('--rounds',type=int,default=99)
    args = arg.parse_args()
    elevated = ctypes.windll.shell32.IsUserAnAdmin() if WIN else os.geteuid()==0
    if elevated or not 3<=args.rounds<=99:
        raise SystemExit('Use an ordinary user and 3 to 99 rounds')
    lab = args.lab.resolve(strict=True)
    out = Path(tempfile.mkdtemp(prefix='results-',dir=lab))
    print(out,flush=True)
    env = {k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC','USER')}
    env.update(PATH='/usr/bin:/bin',GIT_CONFIG_NOSYSTEM='1',GIT_TERMINAL_PROMPT='0',
               GIT_OPTIONAL_LOCKS='0',LC_ALL='C.UTF-8',TERM='xterm-256color')
    rows = direct(lab,env)
    summary = {name:summarize(data) for name,data in rows.items()}
    for name in summary:
        print(name,summary[name]['total'],flush=True)
    (out/'direct.json').write_text(json.dumps(rows))
    modes = ['control','parent','trace'] if WIN else ['control']
    roots = {name:lab/('control' if name=='parent' else name) for name in modes}
    fixtures = {path:fixture(path,env) for path in dict.fromkeys(roots.values())}
    samples = {name:[] for name in modes}
    for block,n in enumerate([args.rounds//2, args.rounds-args.rounds//2]):
        for name in (modes if not block else modes[::-1]):
            values = fish(roots[name],*fixtures[roots[name]],n,name)
            for row in values:
                row['round'] += block*(args.rounds//2)
            samples[name].extend(values)
    for name,values in samples.items():
        (out/(name+'.json')).write_text(json.dumps(values,indent=2))
        groups = {'empty': [v for v in values if v['command']=='nxempty'],
                  'git': [v for v in values if v['command']!='nxempty']}
        summary[name] = {group:summarize(items) for group,items in groups.items()}
        for cmd in COMMANDS[1:]:
            summary[name][cmd] = summarize([r for r in values if r['command']==cmd])
        batches = [[v for v in groups['git'] if v['round']==i] for i in range(args.rounds)]
        totals = [sum(v['wall'] for v in batch) for batch in batches]
        summary[name]['batch'] = describe(totals)
        middle = min(range(len(totals)), key=lambda i: abs(totals[i]-summary[name]['batch']['median']))
        selected = batches[middle]
        summary[name]['representative'] = dict(
            round=middle, total_ms=totals[middle],
            per_query={k:statistics.mean(v[k] for v in selected)
                       for k in selected[0] if k not in ('round','command')})
        for group in groups:
            print(name, group, summary[name][group]['wall'])
    (out/'summary.json').write_text(json.dumps(summary,indent=2))


if __name__=='__main__':
    main()
