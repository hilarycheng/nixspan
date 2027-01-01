"""Repeat the idle Fish handle check against the instrumented H build."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import runpy
import subprocess
import time

lab=Path('build/flow-h').resolve()
flags=subprocess.CREATE_NO_WINDOW
env={k:v for k,v in os.environ.items()
     if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
env.update(HOME=str(lab/'home'),PATH='/bin',LANG='C.UTF-8',TERM='xterm-256color',
           COLUMNS='140',LINES='30',TEMP=str(lab/'tmp'),TMP=str(lab/'tmp'))
idle=runpy.run_path(str(Path(__file__).parents[1]/'profile-libc/compat-check.py'))['idle']
with subprocess.Popen([lab/'bin/nxpool.exe','session','16'],cwd=lab,env=env,creationflags=flags) as server:
    try:
        time.sleep(1)
        idle(lab,env,flags)
    finally:
        try:
            assert server.wait(timeout=20)==0
        except subprocess.TimeoutExpired:
            server.kill()
            raise
