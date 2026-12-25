"""Run serial Windows comparisons in private, disposable install trees."""
import csv
import importlib.util
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import time

def load(path):
    spec=importlib.util.spec_from_file_location('measure',Path(__file__).parent/path)
    m=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m

timer=load('../profile-prompt/measure.py')
fixture=timer.fixture

def bench(tag,repo=None):
    root=Path('build/abc-'+tag).resolve()
    msys=tag=='msys'
    env={k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
    env.update(HOME='/home' if msys else str(root/'home'), PATH=str(root/'usr/bin') if msys else '/bin',
               LANG='C.UTF-8',TERM='xterm-256color',COLUMNS='140',LINES='30',TEMP=str(root/'tmp'),TMP=str(root/'tmp'))
    omf='../../../usr/share/omf' if msys else '/usr/share/omf'
    setup=(f'set -gx OMF_PATH {omf}; set -gx OMF_CONFIG /home/.config/omf; '
           'set -g fish_function_path /home/.config/fish/functions /usr/share/fish/functions; source $OMF_PATH/init.fish')
    cmd=('functions --details fish_prompt; git status --porcelain; echo NXCLEAN$status; for i in '+
         ' '.join(map(str,range(35)))+'; echo NXBEGIN; ls -la; echo NXLS$status; fish_prompt; fish_right_prompt; echo NXEND; end')
    exe=root/('usr/bin/fish.exe' if msys else 'bin/fish-pool.exe')
    timer.wall=[]
    flags=subprocess.CREATE_NO_WINDOW
    server=None
    try:
        if not msys:
            server=subprocess.Popen([root/'bin/nxpool.exe','session','16'],cwd=root,env=env,creationflags=flags)
            time.sleep(1)
        p=timer.timed_run([exe,'-N','-P','-i','-C',setup,'-c',cmd],timeout=150,capture_output=True,check=True,
                          cwd=repo or root/'home/case-io/repo',env=env,stdin=subprocess.DEVNULL,creationflags=flags)
    finally:
        if server and server.wait(timeout=20):
            raise RuntimeError('daemon failed')
    header,*blocks=p.stdout.replace(b'\r\n',b'\n').split(b'NXBEGIN\n')
    assert not p.stderr and header.strip()==(omf+'/themes/default/functions/fish_prompt.fish\nNXCLEAN0').encode(),(header,p.stderr[:400])
    assert len(blocks)==len(timer.wall)==35
    for block in blocks:
        files,prompt=block.split(b'NXLS0\n')
        assert {f'entry{i}'.encode() for i in range(32)} <= {line.split()[-1] for line in files.splitlines() if line.strip()}
        assert b'nxbranch' in prompt and b'\xe2\x97\xa6' in prompt
    times=timer.wall[5:]
    print(tag,median(times),sorted(times)[28],flush=True)
    return times

if __name__=='__main__':
    lx='--lx' in sys.argv
    shared=lx or '--shared' in sys.argv
    lazy='--lazy' in sys.argv
    with Path('build/lx-times.csv' if lx else 'build/shared-times.csv' if shared else 'build/lazy-times.csv' if lazy else 'build/compat-times.csv' if '--compat' in sys.argv else 'build/abc-times.csv').open('w',newline='') as f:
        w=csv.writer(f)
        w.writerow(['variant','round','sample','prompt_ms'])
        tags=['D','F','G','H'] if lx else ['D','E','F','G'] if shared else ['D','E','F'] if lazy else ['D','E'] if '--compat' in sys.argv else ['A','B','C','D0','D']
        for i in range(1,9 if shared else 7 if len(tags)<=3 else 6):
            offset=(i-1)%len(tags)
            order=tags[offset:]+tags[:offset]
            for tag in order:
                for j,t in enumerate(bench(tag),1):
                    w.writerow([tag,i,j,t])
                f.flush()
