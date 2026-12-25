"""Exercise D in a disposable copy, including Git's view of executable changes."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import time

import sys,runpy
lab=Path('build/abc-H' if '--lx' in sys.argv else 'build/abc-G' if '--shared' in sys.argv else 'build/abc-F' if '--lazy' in sys.argv else 'build/abc-E' if '--compat' in sys.argv else 'build/abc-D').resolve()
home=lab/'home'
env={k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
env.update(HOME=str(home),PATH='/bin',LANG='C.UTF-8',TERM='xterm-256color',TEMP=str(lab/'tmp'),TMP=str(lab/'tmp'))
flags=subprocess.CREATE_NO_WINDOW
repo=Path(tempfile.mkdtemp(dir=home))
try:
    shutil.copytree(home/'case-io/repo',repo,dirs_exist_ok=True)
    server=subprocess.Popen([lab/'bin/nxpool.exe','session','16'],cwd=lab,env=env,creationflags=flags)
    try:
        time.sleep(1)
        def check(cmd):
            p=subprocess.run([lab/'bin/fish-pool.exe','-N','-P','-c',cmd],cwd=repo,env=env,
                             creationflags=flags,capture_output=True,stdin=subprocess.DEVNULL,timeout=90)
            assert p.returncode==0 and not p.stderr,(cmd,p.returncode,p.stdout,p.stderr)
            return p.stdout
        check('ea-check')
        if '--lx' in sys.argv or '--shared' in sys.argv or '--compat' in sys.argv or '--lazy' in sys.argv:
            checks=runpy.run_path(str(Path(__file__).with_name('compat-check.py')))
            checks['verify'](repo,lab,check,env,flags)
            if '--lx' in sys.argv:
                runpy.run_path(str(Path(__file__).with_name('lx-wsl.py')))['verify'](repo,check)
            if '--shared' in sys.argv or '--lx' in sys.argv:
                checks['idle'](lab,env,flags)
        for count in [1,32]:
            files=' '.join('entry%d'%i for i in range(count))
            for sign in ['+','-']:
                check('chmod '+sign+'x '+files)
                # Force Git to inspect the file mode even when timestamps match its index.
                for name in files.split():
                    os.utime(repo/name,None)
                diff=check('git -c core.filemode=true diff --summary')
                expected={b' mode change 100644 => 100755 '+n.encode() for n in files.split()} if sign=='+' else set()
                assert set(diff.splitlines())==expected,diff
                print(sign,count,'OK',flush=True)
    finally:
        if server.wait(timeout=20):
            raise RuntimeError('daemon failed')
finally:
    for path in repo.rglob('*'):
        if path.is_file():
            path.chmod(0o600)
    shutil.rmtree(repo)
