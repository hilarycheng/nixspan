"""Test actual execution using an existing Nixspan Native Bash interpreter."""
from pathlib import Path
import os
import runpy
import shutil
import subprocess
import tempfile
import time

import sys
lab=Path('build/abc-H' if '--lx' in sys.argv else 'build/abc-G' if '--shared' in sys.argv else 'build/abc-F').resolve()
home=lab/'home'
env={k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
env.update(HOME=str(home),PATH='/bin',LANG='C.UTF-8',TERM='xterm-256color',TEMP=str(lab/'tmp'),TMP=str(lab/'tmp'))
flags=subprocess.CREATE_NO_WINDOW
bash=lab/'bin/bash-native.exe'
if bash.exists():
    raise RuntimeError('expected a private fixture without an interpreter')
with tempfile.TemporaryDirectory(dir=home) as folder:
    repo=Path(folder)
    for name,head in [('legacy','#!/bin/sh'),('envbash','#!/usr/bin/env bash'),('plain','echo invalid'),('unknown','#!/bin/unknown')]:
        (repo/name).write_bytes((head+'\necho script-ok\n').encode())
    shutil.copyfile('build/bash/lx-bash.exe' if '--lx' in sys.argv else 'build/bash/lazy-bash.exe',bash)
    try:
        server=subprocess.Popen([lab/'bin/nxpool.exe','session','16'],cwd=lab,env=env,creationflags=flags)
        try:
            time.sleep(1)
            def run(cmd,ok=True):
                p=subprocess.run([lab/'bin/fish-pool.exe','-N','-P','-c',cmd],cwd=repo,env=env,
                                 creationflags=flags,capture_output=True,timeout=40,stdin=subprocess.DEVNULL)
                print(cmd,p.returncode,p.stdout[:130],p.stderr[:150],flush=True)
                assert p.returncode==(0 if ok else 126)
                if not ok:
                    assert not p.stdout
                return p.stdout
            for name in ('legacy','envbash'):
                assert run('ls -l '+name).startswith(b'-rw-')
                assert run('./'+name)==b'script-ok\n'
                run('chmod -x '+name)
                run('./'+name,False)
                run('chmod +x '+name)
                assert run('./'+name)==b'script-ok\n'
            if '--lx' in sys.argv:
                verify=runpy.run_path(str(Path(__file__).with_name('lx-wsl.py')))['execute']
                verify(repo,run)
            run('test -x plain; echo X$status')
            run('./plain',False)
            run('./unknown',False)
        finally:
            if server.wait(timeout=20):
                raise RuntimeError('daemon failed')
    finally:
        bash.unlink()
