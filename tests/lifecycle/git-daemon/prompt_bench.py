from pathlib import Path
import csv, math, os, re, shutil, statistics, subprocess
from measure import fixture


def run_prompt(root,check,d,env,old):
    e=dict(env,TERM='xterm-256color',PATH='/bin',COLUMNS='140',LINES='30')

    def prepare():
        for name in ['usr/share/omf','usr/share/fish','usr/share/nixspan']:
            a=check(old/name)
            for f in a.rglob('*'):
                assert f.resolve()==f and not f.is_symlink() and not f.is_junction(),f
            shutil.copytree(a,d/name,copy_function=shutil.copyfile)
        for f in (old/'bin').glob('*.exe'):
            if f.name not in ['fish.exe','fish-prompt.exe','nxgit.exe','bash.exe']:
                shutil.copyfile(check(f),d/'bin'/f.name)
        (d/'interop/git/ucrt64/bin').mkdir(parents=True)
        (d/'interop/git/ucrt64/bin/git.exe').touch()
        (d/'home/.config/omf').mkdir(parents=True)
        (d/'home/.config/omf/theme').write_bytes(b'bobthefish\n')
        (d/'home/.config/fish/functions').mkdir(parents=True)
        (d/'etc/fish').mkdir()
        for src in [old/'etc/fish/ptyra.fish',root/'ports/fish/4.9.3/precreate.fish']:
            shutil.copyfile(check(src),d/'etc/fish'/src.name)
        repo,_=fixture(d/'home',e)
        (repo/'test sub').mkdir()
        return repo
    def fish(repo,cmd,mode=1,brief=False,trace=True,profile=None,timeout=40):
        config=(old/'etc/fish/ptyra.fish').read_text(encoding='utf-8')+'\n'
        if brief:config+='set -g theme_display_git_dirty no\nset -g theme_git_default_branches master main\n'
        if mode:config+=f'set -gu nixspan_git_daemon {mode%2}\n'
        (d/'etc/fish/ptyra.fish').write_text(config,encoding='utf-8',newline='\n')
        setup='source /etc/fish/ptyra.fish; source /etc/fish/precreate.fish'
        args=[d/'bin/fish.exe','-N','-P','-i']
        if profile:args+=['--profile='+profile]
        env=dict(e,NIXSPAN_POOL_TRACE='1') if trace else e
        try:return subprocess.run([*args,'-C',setup,'-c',cmd],cwd=repo,env=env,capture_output=True,timeout=timeout,stdin=subprocess.DEVNULL)
        except subprocess.TimeoutExpired as err:
            print(err.stdout,err.stderr,flush=True)
            raise

    def verify(repo):
        second,_=fixture(root/'build',e)
        ref=check(root/'build/clang/interop/git/ucrt64/bin/git.exe')
        init=dict(e,PATH=str(ref.parent)+';'+str(Path(os.environ['SYSTEMROOT'])/'System32'),
                  HOME=str(second.parent/'home'),GIT_CEILING_DIRECTORIES=str(second.parent))
        subprocess.run([ref,'branch','-m','otherbranch'],cwd=second,env=init,check=True,timeout=10)
        second_path='/'+second.drive[0].lower()+second.as_posix()[2:]
        first_path='/home/'+repo.parent.name+'/repo'
        cmd=f'''fish_prompt; echo
cd 'test sub'; fish_prompt; echo
cd {second_path}; fish_prompt; echo
cd {first_path}; fish_prompt; echo
cd ..; fish_prompt; echo
cd repo; fish_prompt; echo
set -gu nixspan_git_daemon 0; fish_prompt; echo
    set -e -g nixspan_git_daemon; fish_prompt; echo
set -gx nixspan_git_daemon 1; fish_prompt; echo
set -gu nixspan_git_daemon 1; fish_prompt; echo'''
        p=fish(repo,cmd)
        clean=re.sub(rb'\x1b\[[0-9;]*m',b'',p.stdout)
        assert p.returncode==0 and b'otherbranch' in clean and b'test sub' in clean
        assert clean.count(b'nxbranch')==8 and clean.count(b'otherbranch')==1
        assert p.stderr.count(b'daemon-hit ')==66 and p.stderr.count(b'prompt-pool ')==33
        assert p.stderr.count(b'daemon-miss')==1
        line=re.findall(rb'daemon-hit (\d+) (\d+) 0 (\d+) 0',p.stderr)
        assert len(line)==6 and line[0][2]==line[1][2] and [int(t[1]) for t in line]==[1,2,1,1,1,1]
        p=fish(repo,'fish_prompt; echo; echo changed >entry2; fish_prompt; echo; echo one >entry2; fish_prompt; echo')
        assert p.returncode==0
        assert re.findall(rb'daemon-hit \d+ \d+ 2 \d+ (\d+)',p.stderr)==[b'0',b'1',b'0']
        assert p.stdout.count(b'nxbranch')==3
        for mode in [0,2]:
            p=fish(repo,'fish_prompt; echo',mode)
            assert p.returncode==0 and b'nxbranch' in p.stdout and b'daemon-' not in p.stderr
        print('directory and configuration switches, dirty and clean OK',flush=True)

    def collect(repo,batches=4,rounds=8):
        out=d/'prompt.csv'
        rows=[]
        with out.open('x',newline='') as f:
            w=csv.writer(f)
            w.writerow(['daemon','brief','batch','sample','ls_ms','left_ms','right_ms','all_prompt_ms','date_ms'])
            for b in range(batches):
                order=[(0,1),(1,0),(0,0),(1,1)]
                if b%2:order.reverse()
                for mode,brief in order:
                    name=f'fish-{b}-{mode}-{brief}.tsv'
                    cmd='for i in '+' '.join(map(str,range(rounds+2)))+'; ls -lt >/dev/null; fish_prompt; fish_right_prompt; echo; end'
                    p=fish(repo,cmd,mode,brief,False,name)
                    if p.returncode or p.stdout.count(b'nxbranch')!=rounds+2 or p.stderr:
                        raise ValueError((mode,brief,p.returncode,p.stderr[-400:]))
                    profile=(repo/name).read_text()
                    data=[]
                    for key in ['ls -lt >/dev/null','fish_prompt','fish_right_prompt']:
                        vals=[int(t)/1000 for t in re.findall(r'^\s*\d+\s+(\d+) -> '+re.escape(key)+r'$',profile,re.M)]
                        assert len(vals)==rounds+2,(key,len(vals))
                        data.append(vals)
                    dates=[int(t)/1000 for t in re.findall(r'^\s*\d+\s+(\d+) -*> date \$theme_date_format$',profile,re.M)]
                    assert len(dates)==rounds+2
                    for i,(ls,l,r) in enumerate(zip(*data)):
                        row=(mode,brief,b,i-2,ls,l,r,l+r,dates[i])
                        w.writerow(row)
                        if i>=2:rows.append(row)
                    f.flush()
                    print('batch',b,mode,brief,round(statistics.median([x+y for x,y in zip(data[1][2:],data[2][2:])]),2),flush=True)
        for mode,brief in order:
            a=[x for x in rows if x[:2]==(mode,brief)]
            print('daemon',mode,'brief',brief,len(a),[round(statistics.median(z),3) for z in list(zip(*a))[4:]],round(sorted(x[7] for x in a)[math.ceil(len(a)*.95)-1],3))

    repo=prepare()
    verify(repo)
    drive_repo,_=fixture(root/'build',e)
    for mode in [0,1]:
        for brief in [0,1]:
            p=fish(drive_repo,'ls -lt >/dev/null; fish_prompt; fish_right_prompt; echo',mode,brief)
            expected=8 if brief else 11
            assert not p.returncode and b'nxbranch' in p.stdout and b'denied' not in p.stderr
            assert p.stderr.count(b'daemon-hit ' if mode else b'prompt-pool ')==expected,p.stderr
            assert not mode or b'prompt-pool' not in p.stderr
    print('drive path, trace verified',drive_repo,flush=True)
    collect(drive_repo)
