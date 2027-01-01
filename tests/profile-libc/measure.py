"""Profile the installed default OMF theme using the Windows Native test fixture."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
from statistics import median
import csv
import json
import os
import struct
import subprocess
import time

LAB = Path('build/trace7').resolve()
REPO = LAB/'home/case-io/repo'
LOG = LAB/'trace.bin'
WARM, N = perf.WARMUP, perf.ROUNDS
COMMANDS = ['ls', 'git symbolic-ref', 'git rev-parse', 'git diff-index', 'git diff', 'git rev-list', 'date']


def run(run_process=subprocess.run):
    env = {k:v for k,v in os.environ.items()
           if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
    env.update(PATH='/bin', TERM='xterm-256color', COLUMNS='140', LINES='30',
               TEMP=str(LAB/'tmp'), TMP=str(LAB/'tmp'), LANG='C.UTF-8', HOME=str(LAB/'home'))
    setup = ('set -gx OMF_PATH /usr/share/omf; set -gx OMF_CONFIG /home/.config/omf; '
             'set -g fish_function_path /home/.config/fish/functions /usr/share/fish/functions; '
             'source $OMF_PATH/init.fish')
    cmd = ('functions --details fish_prompt; git status --porcelain; echo NXCLEAN$status; '
           'for i in '+' '.join(map(str,range(WARM+N)))+
           '; echo NXBEGIN; ls -la; echo NXLS$status; fish_prompt; fish_right_prompt; echo NXEND; end')
    flags = subprocess.CREATE_NO_WINDOW
    LOG.write_bytes(b'')
    server = subprocess.Popen([LAB/'bin/nxpool.exe','session','16'],cwd=LAB,env=env,creationflags=flags)
    try:
        time.sleep(1)
        p = run_process([LAB/'bin/fish.exe','-N','-P','-i','-C',setup,'-c',cmd],
                           cwd=REPO, env=env, stdin=subprocess.DEVNULL, capture_output=True,
                           creationflags=flags, check=True, timeout=120)
    finally:
        if server.wait(timeout=20):
            raise RuntimeError('session daemon failed')
    head,*blocks = p.stdout.replace(b'\r\n',b'\n').split(b'NXBEGIN\n')
    if p.stderr or head.strip()!=b'/usr/share/omf/themes/default/functions/fish_prompt.fish\nNXCLEAN0':
        raise RuntimeError((head,p.stderr[:500]))
    if len(blocks)!=WARM+N:
        raise ValueError('incomplete run')
    for block in blocks:
        listing,prompt = block.split(b'NXLS0\n')
        names = {line.split()[-1] for line in listing.splitlines() if line.strip()}
        if not {b'.git',*(f'entry{i}'.encode() for i in range(32))} <= names or b'nxbranch' not in prompt:
            raise ValueError('invalid listing or prompt')
    # The instrumented module uses a fixed path. Keep only the current trace in memory.
    global trace_data
    trace_data = LOG.read_bytes()
    LOG.unlink()


def decode():
    names = json.loads((LAB/'names.json').read_text())
    fmt = struct.Struct('<128sQQQQ'+'QQQQ'*len(names))
    records = list(fmt.iter_unpack(trace_data))
    size = len(COMMANDS)
    if len(records)<(WARM+N)*size:
        raise ValueError('missing traces')
    for i,(raw,cycles,ticks,hz,errors,*rows) in enumerate(records[-N*size:]):
        name = raw.rstrip(b'\0').decode()
        expected = COMMANDS[i%size]
        if not name.startswith(expected+' ') or errors or not 0<ticks<hz or not cycles:
            raise ValueError((i,name,errors,ticks,hz))
        scale = ticks*1e6/hz/cycles
        frame = {}
        for api,(calls,total,own,nt) in zip(names,zip(*[iter(rows)]*4)):
            if calls:
                if own>total or total>cycles:
                    raise ValueError((i,api,total,cycles))
                frame[api] = (calls,total*scale,own*scale,nt)
        nt_count = sum(v[0] for k,v in frame.items() if k.startswith('Nt'))
        frame['[module]'] = (1,ticks*1e6/hz,0,nt_count)
        yield name,frame


def summarize():
    groups = {}
    for i,(cmd,frame) in enumerate(decode()):
        for name in (cmd,'[prompt]' if i%7 else '[listing]'):
            group = groups.setdefault(name,{})
            for api,values in frame.items():
                samples = group.setdefault(api,[[0]*4 for _ in range(N)])
                samples[i//7] = [a+b for a,b in zip(samples[i//7],values)]
    with (perf.PROFILE/'profile.csv').open('w',newline='') as out:
        writer = csv.writer(out)
        writer.writerow(['command','function','rounds','calls_total','inclusive_us_total','self_us_total',
                         'nt_calls_total','calls_p50','inclusive_us_p50','self_us_p50','nt_calls_p50'])
        for cmd,group in groups.items():
            for api,rows in sorted(group.items()):
                cols = list(zip(*rows))
                for field, values in zip(('calls', 'inclusive us', 'self us', 'NT calls'), cols):
                    perf.series(f'libc {cmd} {api} {field}', values)
                writer.writerow([cmd,api,N,*[round(sum(x),3) for x in cols],
                                 *[round(median(x),3) for x in cols]])


if __name__=='__main__':
    run()
    summarize()
