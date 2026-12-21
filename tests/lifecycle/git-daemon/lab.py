import ast, csv, ctypes, hashlib, math, os, shutil, statistics, subprocess, sys, tempfile
from pathlib import Path
sys.dont_write_bytecode=True
root=Path(__file__).resolve().parents[3]
if not __debug__ or os.name!='nt' or Path.cwd()!=root or ctypes.windll.shell32.IsUserAnAdmin():
    raise SystemExit('Requires an ordinary Windows account in the repository root')
if len(sys.argv) not in (3,4):
    raise SystemExit('Usage: lab.py build/warm.<id> build/generic.<id> [build/prompt.<id>]')
lab,generic=[root/p for p in sys.argv[1:3]]
for folder,pattern in [(lab,'warm.'),(generic,'generic.')]:
    if folder.parent!=root/'build' or not folder.name.startswith(pattern) or folder.resolve(strict=True)!=folder:
        raise ValueError(folder)
sdk=generic/'sysroot/lib'
test=root/'tests/lifecycle/git-daemon'
tools=root/'build/llvm-host/clang64/bin'
def check(p):
    assert p.is_relative_to(root) and p.resolve(strict=True)==p and (not p.is_file() or p.stat().st_nlink==1),p
    return p
for p in (root,root/'build',lab,sdk,tools,root/'tests/lifecycle'): check(p)


def newstage():
    d=Path(tempfile.mkdtemp(dir=root/'build',prefix='daemon-'))
    print(d,flush=True)
    for x in ['etc','bin','home','tmp','obj']:(d/x).mkdir()
    (d/'etc/fstab').touch()
    (d/'etc/nixspan.conf').write_text('[user]\nhome = /home\n[performance]\ngit_precreate = 2\ngit_prewarm = 1\n')
    return d

def setup(d):
    for x in ['etc','bin','home','tmp','obj']:check(d/x)
    os.environ.update(TEMP=str(d/'tmp'),TMP=str(d/'tmp'),TMPDIR=str(d/'tmp'),HOME=str(d/'home'),NIXSPAN_LIBDIR=str(lab/'lib'),VSCMD_SKIP_SENDTELEMETRY='1')
    os.environ['PATH']=str(tools)+os.pathsep+'C:/msys64/clang64/bin;C:/msys64/usr/bin;'+os.environ['PATH']
    for k in ('CL','_CL_','LINK','_LINK_','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIB','INCLUDE'):os.environ.pop(k,None)
    sys.path.insert(0,str(root/'ports/git/2.56.1'))
    sys.path.insert(0,str(root/'tests/lifecycle'))

def build_server(d):
    from probe import FALLBACKS
    w=lab/'work'
    lib=lab/'lib'
    rel=lab/'release'
    src=w/'git-2.56.1'
    port=root/'ports/git/2.56.1'
    recipe=ast.parse((port/'native.py').read_text())
    defines=next(ast.literal_eval(n.value) for n in ast.walk(recipe) if isinstance(n,ast.Assign) and isinstance(n.targets[0],ast.Name) and n.targets[0].id=='defines')
    assert 'errno=ENOTSUP;\n\treturn -1;' in (src/'run-command.c').read_text().split('int start_command(struct child_process *cmd)\n{')[1][:60]
    cc=tools/'clang.exe'
    res=Path(subprocess.check_output([cc,'-print-resource-dir'],text=True).strip())
    flags='--target=x86_64-pc-windows-msvc -ffreestanding -fno-ms-compatibility -fno-short-wchar -std=c17 -U_WIN32 -U_WIN64 -D__NIXSPAN__ -DNATIVE -nostdinc -fno-builtin -funwind-tables -fstack-protector-strong -Xclang -cfguard -ffunction-sections -fdata-sections -O2 -U_MSC_VER -fgnuc-version=4.2.1 -Werror'.split()
    for inc in (root/'include/posix',root/'include/libc',root/'include',res/'include',root/'include/freestanding'):
        flags+=['-isystem',inc]
    obj=d/'obj/service.obj'
    subprocess.run([cc,*flags,'-I.', '-Icompat/regex','-I'+str(w/'zlib-1.3.1'),*['-D'+a for a in defines+FALLBACKS],'-include',port/'local.h','-c',port/'daemon.c','-o',obj],cwd=src,check=True)
    objs=sorted((w/'obj').rglob('*.obj'))
    assert len(objs)==311
    objs=[(rel/o.name if o.name in ('common-exit.obj','git.obj') and o.parent==w/'obj' else o) for o in objs if o.name!='common-main.obj']
    files=[obj,*objs,w/'local.obj',w/'zlib.lib',sdk/'crt0.obj',lib/'posix.lib',sdk/'libc.lib',lib/'ntdll.lib',lib/'jump.lib',lib/'support.lib']
    for f in files:check(f)
    out=d/'bin/nxgitd.exe'
    rsp=d/'obj/server.rsp'
    rsp.write_text('\n'.join('"'+str(p)+'"' for p in files))
    ld='/nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat /guard:cf /cetcompat /subsystem:native /entry:entry /nodefaultlib /opt:ref /stack:8388608 /threads:1'.split()
    subprocess.run([tools/'lld-link.exe',*ld,'/out:'+str(out),'@'+str(rsp)],check=True)
    pe=subprocess.check_output([tools/'llvm-readobj.exe','--coff-load-config','--coff-imports','--file-headers','--coff-debug-directory',out],text=True)
    assert [s.split(': ')[1].lower() for s in pe.splitlines() if s.strip().startswith('Name: ')]==['ntdll.dll']
    for word in ['IMAGE_SUBSYSTEM_NATIVE','NX_COMPAT','DYNAMIC_BASE','HIGH_ENTROPY_VA','GUARD_CF','CET_COMPAT','GuardCFCheckDispatch: 0x1','SecurityCookie: 0x1']:
        assert word in pe,word
    print('service verified',out.stat().st_size,hashlib.sha256(out.read_bytes()).hexdigest(),flush=True)


def build_host(d):
    stage=d

    vswhere=Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs=Path(subprocess.check_output([vswhere,'-latest','-products','*','-requires','Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip())
    bat=vs/'VC/Auxiliary/Build/vcvars64.bat'
    assert bat.is_file()
    ve=os.environ.copy()
    for k in ['CL','_CL_','LINK','_LINK_','CPATH','C_INCLUDE_PATH']:ve.pop(k,None)
    ve.update(VSCMD_SKIP_SENDTELEMETRY='1',TEMP=str(stage/'tmp'),TMP=str(stage/'tmp'))
    settings=subprocess.check_output('cmd.exe /d /s /c "call "'+str(bat)+'" >nul && set"',env=ve,text=True,errors='replace')
    for s in settings.splitlines():
        k,_,v=s.partition('=')
        if k.upper() in ['INCLUDE','LIB','LIBPATH']:ve[k.upper()]=v
    assert ve['LIB'] and ve['INCLUDE']
    obj=d/'obj'
    cc='--driver-mode=cl --target=x86_64-pc-windows-msvc /nologo /TC /std:c17 /O2 /W4 /WX /utf-8 /GS /guard:cf /sdl /MD /clang:-fno-builtin /DNATIVE /D_WIN32_WINNT=0x0A00 /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE /c /UNATIVE /Isrc'.split()
    if len(sys.argv)==4:
        obj=d/'obj/fish.obj'
        subprocess.run([tools/'clang.exe',*cc,'/DNX_PROMPT_POOL','/DNX_FISH_PREWARM','/DNX_FISH_DAEMON','/Fo'+str(obj),'src/win32-launch.c'],env=ve,check=True)
        ld='/nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat /guard:cf /cetcompat /subsystem:console /stack:8388608 /include:main'.split()
        libs='bcrypt.lib advapi32.lib kernel32.lib ole32.lib oleaut32.lib legacy_stdio_definitions.lib ntdll.lib userenv.lib ws2_32.lib dbghelp.lib msvcrt.lib'.split()
        subprocess.run([tools/'lld-link.exe',*ld,'/out:'+str(d/'bin/fish.exe'),'build/fish/fish-shell.lib','build/fish/pcre2-32.lib',obj,*libs],env=ve,check=True)
        return
    subprocess.run([tools/'clang.exe', *cc, '/Fo'+str(obj/'compare.obj'),test/'compare.c'],cwd=root, env=ve,check=True)
    ld='/nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608'.split()
    subprocess.run([tools/'lld-link.exe',*ld,'/out:'+str(stage/'bin/driver.exe'),obj/'compare.obj','advapi32.lib','bcrypt.lib','ntdll.lib','kernel32.lib','msvcrt.lib','psapi.lib'],env=ve,check=True)


def mkrepo(d):
    from measure import fixture
    repo,_=fixture(d/'home',env)
    print(repo,flush=True)
    return repo

def run(repo,*args):
    subprocess.run([d/'bin/driver.exe',*args],cwd=repo,env=env,timeout=45,stdin=subprocess.DEVNULL,check=True)

def changes():
    repo=mkrepo(d)
    ref=check(root/'build/clang/interop/git/ucrt64/bin/git.exe')
    e=dict(env,PATH=str(ref.parent)+';'+str(Path(os.environ['SYSTEMROOT'])/'System32'),
           HOME=str(repo.parent/'home'),GIT_CEILING_DIRECTORIES=str(repo.parent))
    def git(*args):
        subprocess.run([ref,*args],cwd=repo,stdin=subprocess.DEVNULL,env=e,check=True,timeout=15,stdout=subprocess.DEVNULL)
    with subprocess.Popen([d/'bin/driver.exe','changes'],cwd=repo,env=e,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as p:
        def sample(start=False):
            if not start:
                p.stdin.write('\n')
                p.stdin.flush()
            s=p.stdout.readline()
            print(s.strip(),flush=True)
            assert s and p.poll() is None
        sample(True)
        check(repo/'entry1').write_bytes(b'two\n')
        git('add','entry1')
        sample()
        git('commit','-qm','second')
        sample()
        git('tag','v1')
        sample()
        git('branch','-m','next')
        sample()
        git('update-ref','refs/stash','HEAD')
        sample()
        git('tag','-d','v1')
        git('update-ref','-d','refs/stash')
        sample()
        git('branch','--unset-upstream')
        sample()
        git('branch','--set-upstream-to=base','next')
        git('pack-refs','--all')
        sample()
        git('branch','-f','base','HEAD')
        git('branch','behind','HEAD~1')
        git('branch','--set-upstream-to=base','behind')
        git('symbolic-ref','HEAD','refs/heads/behind')
        sample()
        p.stdin.close()
        assert p.wait(timeout=10)==0


d=newstage()
setup(d)
env={k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC','TEMP','TMP')}
env.update(GIT_CONFIG_NOSYSTEM='1',GIT_OPTIONAL_LOCKS='0',GIT_TERMINAL_PROMPT='0',LC_ALL='C.UTF-8')
src=check(generic/'bin/nxgit.exe')
check(root/'build/clang/interop/git/ucrt64/bin/git.exe')
print('generic',hashlib.sha256(src.read_bytes()).hexdigest(),flush=True)
shutil.copyfile(src,d/'bin/nxgit.exe')
build_server(d)
build_host(d)
if len(sys.argv)==4:
    old=check(root/sys.argv[3])
    if old.parent!=root/'build' or not old.name.startswith('prompt.'):
        raise ValueError(old)
    from prompt_bench import run_prompt
    run_prompt(root,check,d,env,old)
    sys.exit(0)
repo=mkrepo(d)
run(repo,'security')
changes()
run(repo,'stress')


out=d/'timing.csv'
with out.open('x') as w:
    subprocess.run([d/'bin/driver.exe','bench'],cwd=repo,env=env,stdin=subprocess.DEVNULL,stdout=w,check=True,timeout=160)
def report(out):
    rows=list(csv.DictReader(out.open()))
    assert len(rows)==80
    print('mode metric median p95 min max first_half second_half (ms)')
    for mode in ['seed','demand','all']:
        sub=[r for r in rows if mode=='all' or r['mode']==mode]
        for key in ['pool_ms','once_first_ms','once_exit_ms','daemon_ms','oneshot']:
            v=[float(r[key]) if key!='oneshot' else float(r['once_first_ms'])+float(r['once_exit_ms']) for r in sub]
            print(mode,key,*[round(x,3) for x in [statistics.median(v),sorted(v)[math.ceil(.95*len(v))-1],min(v),max(v),statistics.median(v[:len(v)//2]),statistics.median(v[len(v)//2:])]])
report(out)
