"""Compare isolated J/K/L installs on Windows. Run from the project root."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from contextlib import ExitStack,contextmanager
import csv
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import tempfile
import time

bench=runpy.run_path(str(Path(__file__).with_name('abc.py')))['bench']


@contextmanager
def configs(root,present):
    paths={'system':root/'etc/gitconfig','global':root/'home/.gitconfig',
           'xdg':root/'home/.config/git/config'}
    with ExitStack() as stack:
        assert not any(p.exists() for p in paths.values())
        if present:
            for key,p in paths.items():
                if not p.parent.exists():
                    p.parent.mkdir()
                    stack.callback(p.parent.rmdir)
                with p.open('x') as f:
                    stack.callback(p.unlink)
                    f.write(f'[nxtest]\n {key} = yes\n')
        yield


def prepare(root,repo,n):
    env={k:v for k,v in os.environ.items()
         if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
    env.update(HOME=str(root/'home'),PATH='/bin',LANG='C.UTF-8',TERM='xterm-256color',
               TEMP=str(root/'tmp'),TMP=str(root/'tmp'))
    flags=subprocess.CREATE_NO_WINDOW
    with subprocess.Popen([root/'bin/nxpool.exe','session','16'],cwd=root,env=env,creationflags=flags) as server:
        try:
            time.sleep(1)
            def git(cmd):
                p=subprocess.run([root/'bin/fish.exe','-N','-P','-c',cmd],cwd=repo,env=env,
                                 creationflags=flags,capture_output=True,stdin=subprocess.DEVNULL,timeout=300)
                assert not p.returncode and not p.stderr,(cmd,p.returncode,p.stderr[:400],p.stdout[:200])
                return p.stdout.splitlines()
            if n>32:
                assert git('git add bulk; and set tree (git write-tree); '
                           'and set id (git commit-tree $tree -m fixture); '
                           'and git update-ref refs/heads/nxbranch $id; '
                           'and git update-ref refs/heads/base $id; and echo ready')==[b'ready']
            files=git('git ls-files')
            assert len(files)==n,(n,len(files))
            with configs(root,True):
                assert git('git config --get nxtest.system; git config --get nxtest.global; '
                           'git config --get nxtest.xdg')==[b'yes']*3
            assert not git('git status --porcelain')
        finally:
            try:
                assert server.wait(timeout=20)==0
            except subprocess.TimeoutExpired:
                server.kill()
                raise


direct='--direct' in sys.argv
tags='KLM' if direct else 'JKL'
prefix='direct' if direct else 'effective'


def matrix():
    with (perf.PROFILE/f'{prefix}-times.csv').open('w',newline='') as stream:
        out=csv.writer(stream)
        out.writerow('files config variant round sample prompt_ms'.split())
        for n in (32,1000,10000):
            with ExitStack() as stack:
                cases={}
                for tag in tags:
                    root=Path('build/abc-'+tag).resolve()
                    base=root/'home/case-io/repo'
                    repo=Path(stack.enter_context(tempfile.TemporaryDirectory(dir=base.parent)))
                    shutil.copytree(base,repo,dirs_exist_ok=True)
                    if n>32:
                        (repo/'bulk').mkdir()
                        for i in range(32,n):
                            (repo/f'bulk/entry{i}').write_bytes(b'row\n')
                    prepare(root,repo,n)
                    cases[tag]=(root,repo)
                    print(tag,n,'ready',flush=True)
                for i,order in enumerate((tags,tags[1:]+tags[0],tags[2:]+tags[:2]),1):
                    for present in ((False,True) if i%2 else (True,False)):
                        label='present' if present else 'missing'
                        print(n,label,i,flush=True)
                        for tag in order:
                            root,repo=cases[tag]
                            with configs(root,present):
                                times=bench(tag,repo)
                            for j,t in enumerate(times,1):
                                out.writerow([n,label,tag,i,j,t])
                            stream.flush()


def trace():
    script=Path(__file__).with_name('paths.py')
    with (perf.PROFILE/f'{prefix}-counts.csv').open('w',newline='') as f:
        out=csv.writer(f)
        out.writerow('variant config create open query successful_opens failed_opens access_read access_exists'.split())
        for tag in tags:
            root=Path('build/abc-t'+tag).resolve()
            for present in (False,True):
                with configs(root,present):
                    subprocess.run([sys.executable,'-B',script,tag],check=True)
                with (perf.PROFILE/f'lookup-{tag}.csv').open(encoding='utf8') as src:
                    rows=[r for r in csv.DictReader(src) if r['command']!='ls']
                assert all(r['samples']=='99' for r in rows)
                calls=[sum(r['api']==api for r in rows) for api in
                       ('NtCreateFile','NtOpenFile','NtQueryInformationByName')]
                opens=[r for r in rows if r['api']!='NtQueryInformationByName']
                ok=sum(r['ntstatus']=='00000000' for r in opens)
                modes=[sum(r['outer_span']=='access' and r['access']==mask for r in opens)
                       for mask in ('0x100081','0x100080')]
                out.writerow([tag,'present' if present else 'missing',*calls,ok,len(opens)-ok,*modes])
                f.flush()


if __name__=='__main__':
    if '--trace' in sys.argv:
        trace()
    else:
        matrix()
