"""Run serial Windows comparisons in private, disposable install trees."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import csv
import importlib.util
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
from statistics import median
import subprocess
import time

def load(path):
    spec=importlib.util.spec_from_file_location('measure',Path(__file__).parent/path)
    m=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m

timer=load('../profile-prompt/measure.py')
fixture=timer.fixture

def bench(tag,repo=None,samples=perf.ROUNDS,warmup=perf.WARMUP):
    root=Path('build/abc-'+tag).resolve()
    msys=tag=='msys'
    env={k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
    env.update(HOME='/home' if msys else str(root/'home'), PATH=str(root/'usr/bin') if msys else '/bin',
               LANG='C.UTF-8',TERM='xterm-256color',COLUMNS='140',LINES='30',TEMP=str(root/'tmp'),TMP=str(root/'tmp'))
    omf='../../../usr/share/omf' if msys else '/usr/share/omf'
    setup=(f'set -gx OMF_PATH {omf}; set -gx OMF_CONFIG /home/.config/omf; '
           'set -g fish_function_path /home/.config/fish/functions /usr/share/fish/functions; source $OMF_PATH/init.fish')
    cmd=('functions --details fish_prompt; git status --porcelain; echo NXCLEAN$status; for i in '+
         ' '.join(map(str,range(samples+warmup)))+'; echo NXBEGIN; ls -la; echo NXLS$status; fish_prompt; fish_right_prompt; echo NXEND; end')
    exe=root/('usr/bin/fish.exe' if msys else 'bin/fish.exe')
    timer.wall=[]
    flags=subprocess.CREATE_NO_WINDOW
    server=None
    try:
        if not msys:
            server=subprocess.Popen([root/'bin/nxpool.exe','session','16'],cwd=root,env=env,creationflags=flags)
            time.sleep(1)
        p=timer.timed_run([exe,'-N','-P','-i','-C',setup,'-c',cmd],timeout=300,capture_output=True,check=True,
                          cwd=repo or root/'home/case-io/repo',env=env,stdin=subprocess.DEVNULL,creationflags=flags)
    finally:
        if server:
            try:
                if server.wait(timeout=20):
                    raise RuntimeError('daemon failed')
            finally:
                if server.poll() is None:
                    server.kill()
                    server.wait()
    header,*blocks=p.stdout.replace(b'\r\n',b'\n').split(b'NXBEGIN\n')
    assert not p.stderr and header.strip()==(omf+'/themes/default/functions/fish_prompt.fish\nNXCLEAN0').encode(),(header,p.stderr[:400])
    assert len(blocks)==len(timer.wall)==samples+warmup
    for block in blocks:
        files,prompt=block.split(b'NXLS0\n')
        assert {f'entry{i}'.encode() for i in range(32)} <= {line.split()[-1] for line in files.splitlines() if line.strip()}
        assert b'nxbranch' in prompt and b'\xe2\x97\xa6' in prompt
    times=timer.wall[warmup:]
    perf.series(f'libc {tag} prompt ms', times, samples)
    return times

if __name__=='__main__':
    comparisons={
        '--access': ('access',['J','K'],8),
        '--probe': ('probe',['H','I','J'],6),
        '--lookup': ('lookup',['H','I'],8),
        '--lx': ('lx',['D','F','G','H'],8),
        '--shared': ('shared',['D','E','F','G'],8),
        '--lazy': ('lazy',['D','E','F'],6),
        '--compat': ('compat',['D','E'],6),
    }
    prefix,tags,rounds=next((v for k,v in comparisons.items() if k in sys.argv),
                            ('abc',['A','B','C','D0','D'],5))
    with (perf.PROFILE/f'{prefix}-times.csv').open('w',newline='') as f:
        w=csv.writer(f)
        w.writerow(['variant','round','sample','prompt_ms'])
        for i in range(1,rounds+1):
            offset=(i-1)%len(tags)
            order=tags[offset:]+tags[:offset]
            for tag in order:
                for j,t in enumerate(bench(tag),1):
                    w.writerow([tag,i,j,t])
                f.flush()
