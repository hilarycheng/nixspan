"""Exercise Native access checks in disposable Windows benchmark directories."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import csv
import ctypes
from contextlib import ExitStack
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import shutil
from statistics import median
import subprocess
import tempfile
import time
import threading

names=['exe_R','exe_F','exe_X','alias_X','alias_stat','missing_R','missing_F','present_R','present_F','pair']


def verify_changes(lab,repo,env,flags):
    path=repo/'changing'
    path.write_bytes(b'A')
    kernel=ctypes.windll.kernel32
    kernel.CreateFileW.restype=ctypes.c_void_p
    args=[lab/'bin/fish.exe','-N','-P','-c','access-check changes']
    with subprocess.Popen(args,cwd=repo,env=env,creationflags=flags,
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE) as child:
        timer=threading.Timer(90,child.kill)
        timer.start()
        try:
            def signal(reply):
                child.stdin.write(reply)
                child.stdin.flush()

            for action in [b'D',b'S',b'U',b'B']*8:
                # Wait for the child to finish both R_OK calls before mutating.
                if child.stdout.read(1)!=b'?':
                    raise RuntimeError((action,child.wait(timeout=5)))
                with ExitStack() as cleanup:
                    if action==b'D':
                        acl=['icacls',str(path)]
                        cleanup.callback(subprocess.run,[*acl,'/reset'],check=True,capture_output=True)
                        subprocess.run([*acl,'/deny','*S-1-1-0:(RD)'],check=True,capture_output=True)
                    elif action==b'S':
                        handle=ctypes.c_void_p(kernel.CreateFileW(str(path),0x80000000,0,None,3,0,None))
                        assert handle.value!=ctypes.c_void_p(-1).value
                        cleanup.callback(kernel.CloseHandle,handle)
                    elif action==b'U':
                        path.unlink()
                    else:
                        other=repo/'replacement'
                        other.write_bytes(b'B')
                        other.replace(path)
                    signal(action)
                    if child.stdout.read(1)!=b'!':
                        raise RuntimeError((action,child.wait(timeout=5)))
                path.write_bytes(b'A')
                signal(b'A')
            assert child.wait(timeout=10)==0,child.returncode
        finally:
            timer.cancel()
            timer.join()
            if child.poll() is None:
                child.kill()
    print(lab.name,'32 access/fopen changes passed',flush=True)


def run(tag,round_id):
    lab=Path('build/abc-'+tag).resolve()
    env={k:v for k,v in os.environ.items()
         if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
    env.update(HOME=str(lab/'home'),PATH='/bin',LANG='C.UTF-8',TERM='xterm-256color',
               TEMP=str(lab/'tmp'),TMP=str(lab/'tmp'))
    flags=subprocess.CREATE_NO_WINDOW
    with tempfile.TemporaryDirectory(dir=lab/'home') as folder:
        repo=Path(folder)
        (repo/"present").write_bytes(b"plain")
        for i in range(16):
            shutil.copyfile(lab/'bin/nxpool.exe',repo/f'tool{i}.exe')
        def check(cmd):
            p=subprocess.run([lab/'bin/fish.exe','-N','-P','-c',cmd],cwd=repo,env=env,
                             creationflags=flags,capture_output=True,stdin=subprocess.DEVNULL,timeout=60)
            assert not p.returncode and not p.stderr,(tag,cmd,p.returncode,p.stderr[:200])
            return p.stdout
        with subprocess.Popen([lab/'bin/nxpool.exe','session','16'],cwd=lab,env=env,creationflags=flags) as server:
            try:
                time.sleep(1)
                if round_id==1:
                    verify_changes(lab,repo,env,flags)
                    with ExitStack() as cleanup:
                        for name,bits in [('deny','RD,WD'),('nosync','S')]:
                            denied=repo/name
                            denied.write_bytes(b'denied')
                            acl=['icacls',str(denied)]
                            cleanup.callback(subprocess.run,[*acl,'/reset'],check=True,capture_output=True)
                            subprocess.run([*acl,'/deny',f'*S-1-1-0:({bits})'],check=True,capture_output=True)
                        locked=repo/'locked'
                        locked.write_bytes(b'locked')
                        kernel=ctypes.windll.kernel32
                        kernel.CreateFileW.restype=ctypes.c_void_p
                        h=ctypes.c_void_p(kernel.CreateFileW(str(locked),0x80000000,0,None,3,0,None))
                        assert h.value!=ctypes.c_void_p(-1).value
                        cleanup.callback(kernel.CloseHandle,h)
                        check('access-check')
                        print(tag,'ACL, sharing, link and resource checks passed',flush=True)
                lines=check('access-check bench').decode('ascii').splitlines()
                samples=[[int(t)/16000 for t in line.split(',')] for line in lines]
                assert len(samples)==99 and all(len(row)==len(names) and min(row)>0 for row in samples)
                for field, values in zip(names, zip(*samples)):
                    perf.series(f'{round_id} {tag} {field} us', values)
                print(round_id,tag,[round(median(v),2) for v in zip(*samples)],flush=True)
                return samples
            finally:
                try:
                    assert server.wait(timeout=20)==0
                except subprocess.TimeoutExpired:
                    server.kill()
                    raise


if __name__=='__main__':
    prefix='direct' if '--direct' in sys.argv else 'effective' if '--effective' in sys.argv else 'access'
    with (perf.PROFILE/f'{prefix}-exe.csv').open('w',newline='') as f:
        out=csv.writer(f)
        out.writerow(['variant','round','sample',*[key+'_us' for key in names]])
        for i in range(1,7):
            order=('JK' if i%2 else 'KJ')
            if prefix in ('effective','direct'):
                order=('JKL','KLJ','LJK','LKJ','KJL','JLK')[i-1]
                if prefix=='direct':
                    order=order.translate(str.maketrans('JKL','KLM'))
            for tag in order:
                for j,row in enumerate(run(tag,i),1):
                    out.writerow([tag,i,j,*row])
                f.flush()
