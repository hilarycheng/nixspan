import json
import statistics
from datetime import datetime
import os
from pathlib import Path
import subprocess
import sys
import time

queries = [
    'rev-parse --git-dir',
    'diff --cached --no-ext-diff --quiet --exit-code',
    'rev-parse --verify --quiet refs/stash',
    'rev-list --left-right @{upstream}...HEAD',
    'describe --tags --exact-match',
    'symbolic-ref --quiet --short HEAD',
    'rev-parse --show-prefix',
    'rev-parse --show-toplevel',
]

def linux(repo):
    if os.geteuid() == 0:
        raise ValueError('Use an ordinary account')
    env = dict(PATH='/usr/bin:/bin', HOME='/nonexistent', LC_ALL='C',
               GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null',
               GIT_OPTIONAL_LOCKS='0', GIT_TERMINAL_PROMPT='0',
               GIT_NO_REPLACE_OBJECTS='1', GIT_NO_LAZY_FETCH='1')
    rows=[]
    for i in range(13):
        for trace in (False, True):
            row=[]
            for j,q in enumerate(queries):
                start = time.perf_counter_ns()
                r = subprocess.run(['/usr/bin/git', *q.split()], cwd=repo,
                                   env=dict(env, GIT_TRACE2_EVENT='2') if trace else env,
                                   capture_output=True, stdin=subprocess.DEVNULL, timeout=4)
                elapsed = (time.perf_counter_ns()-start)/1e6
                events = [json.loads(s) for s in r.stderr.splitlines() if s.startswith(b'{"event":')]
                if r.returncode != (0,0,1,0,128,0,0,0)[j]:
                    raise ValueError((q,r.returncode,r.stderr[-150:]))
                if trace:
                    start, name, end = [next(e for e in events if e['event']==kind)
                                        for kind in ('start','cmd_name','exit')]
                    setup = start['t_abs']*1000 + (datetime.fromisoformat(name['time'].replace('Z','+00:00')) -
                                                 datetime.fromisoformat(start['time'].replace('Z','+00:00'))).total_seconds()*1000
                    row.append([setup,end['t_abs']*1000-setup])
                else:
                    row.append(elapsed)
            if not trace:
                base=row
            elif i:
                rows.append([[t,*parts] for t,parts in zip(base,row)])
    for j in range(9):
        series=[row[j] if j<8 else [sum(col) for col in zip(*row)] for row in rows]
        print(j, *[round(statistics.median(col),3) for col in zip(*series)])

if __name__ == '__main__':
    import shutil
    import tempfile
    repo=Path(sys.argv[1]).resolve(strict=True)
    if os.geteuid()==0 or not (repo/'.git').is_dir():
        raise ValueError(repo)
    with tempfile.TemporaryDirectory(prefix='nixspan-',dir='/tmp') as tmp:
        copy=Path(tmp)/'repo'
        shutil.copytree(repo,copy,symlinks=True)
        print('WSL native',subprocess.check_output(['stat','-f','-c','%T',tmp]).decode().strip())
        linux(copy)
    print('WSL mounted')
    linux(repo)
