"""Exercise Native access checks in disposable Windows benchmark directories."""
import csv
import os
from pathlib import Path
import shutil
from statistics import median
import subprocess
import tempfile
import time

names=['exe_R','exe_F','exe_X','alias_X','alias_stat','missing_R','missing_F','present_R','present_F']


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
            p=subprocess.run([lab/'bin/fish-pool.exe','-N','-P','-c',cmd],cwd=repo,env=env,
                             creationflags=flags,capture_output=True,stdin=subprocess.DEVNULL,timeout=60)
            assert not p.returncode and not p.stderr,(tag,cmd,p.returncode,p.stderr[:200])
            return p.stdout
        with subprocess.Popen([lab/'bin/nxpool.exe','session','16'],cwd=lab,env=env,creationflags=flags) as server:
            try:
                time.sleep(1)
                if round_id==1:
                    denied=repo/'deny'
                    denied.write_bytes(b'read denied')
                    acl=['icacls',str(denied)]
                    try:
                        # Everyone, data rights only. Leave attributes and deletion available.
                        subprocess.run([*acl,'/deny','*S-1-1-0:(RD,WD)'],check=True,capture_output=True)
                        check('access-check')
                        print(tag,'ACL, link and resource checks passed',flush=True)
                    finally:
                        subprocess.run([*acl,'/reset'],check=True,capture_output=True)
                lines=check('access-check bench').decode('ascii').splitlines()
                samples=[[int(t)/16000 for t in line.split(',')] for line in lines]
                assert len(samples)==30 and all(len(row)==len(names) and min(row)>0 for row in samples)
                print(round_id,tag,[round(median(v),2) for v in zip(*samples)],flush=True)
                return samples
            finally:
                try:
                    assert server.wait(timeout=20)==0
                except subprocess.TimeoutExpired:
                    server.kill()
                    raise


if __name__=='__main__':
    with Path('build/access-exe.csv').open('w',newline='') as f:
        out=csv.writer(f)
        out.writerow(['variant','round','sample',*[key+'_us' for key in names]])
        for i in range(1,7):
            for tag in ('JK' if i%2 else 'KJ'):
                for j,row in enumerate(run(tag,i),1):
                    out.writerow([tag,i,j,*row])
                f.flush()
