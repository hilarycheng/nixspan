if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf

def generate(root, out):
    def patch(name, edits):
        text = (root/'src'/name).read_text(encoding='utf8')
        for old, new in edits:
            if text.count(old) != 1:
                raise ValueError((name, old))
            text = text.replace(old, new)
        with (out/Path(name).name).open('x', encoding='utf8') as stream:
            stream.write(text)
    patch('startup.c', [('ENTRY_MARK(3);', 'ENTRY_MARK(3);\n    extern void sample_open(void);\n    sample_open();')])
    patch('daemon/lease.h', [
        ('HANDLE *module)', 'HANDLE *module,long long *marks)'),
        ('pin_tool(name,&exe,&lib)', 'pin_tool(name,&exe,&lib,NULL)'),
        ('    ok=SetFilePointerEx(lib', '    if(marks) marks[0]=life_counter();\n    ok=SetFilePointerEx(lib'),
        ('    got==sizeof pair && !memcmp(tag,pair,sizeof tag);', '    got==sizeof pair && !memcmp(tag,pair,sizeof tag);\n    if(marks) marks[1]=life_counter();')])
    patch('daemon/native.c', [
        ('#include "lease.h"', '#include "lifecycle/child.h"\n#include "lease.h"'),
        ('const WCHAR *cwd,HANDLE write)', 'const WCHAR *cwd,HANDLE write,long long *marks)'),
        ('&c->tool_dll)', '&c->tool_dll,marks)'),
        ('    box->caller=', '    marks[2]=life_counter();\n    box->caller='),
        ('    size_t n=wcslen(root.base);', '    marks[3]=life_counter();\n    size_t n=wcslen(root.base);'),
        ('BOOL ok=bind_query(c,op,cwd,w);', 'long long marks[4]={0};\n    BOOL ok=bind_query(c,op,cwd,w,marks);'),
        ('    *size=0;\n    if(!pool_alive', '    long long begin=life_counter();\n    *size=0;\n    if(!pool_alive'),
        ('    CloseHandle(w);\n    if(!ok', '    CloseHandle(w);\n    long long bound=life_counter();\n    if(!ok'),
        ('    DWORD n=0;\n    if(!GetExitCodeProcess', '    long long exited=life_counter();\n    DWORD n=0;\n    if(!GetExitCodeProcess'),
        ('    result=n;', '''    long long record[15];
    if(*size<sizeof record) goto done;
    *size-=(DWORD)sizeof record;
    memcpy(record,data+*size,sizeof record);
    memset(data+*size,0,sizeof record);
    if(record[0]!=0x4e584754){*size=0;goto done;}
    LARGE_INTEGER freq;
    if(!QueryPerformanceFrequency(&freq)) goto done;
    fprintf(stderr,"stages %lu %lu %lld %lld %lld %lld",op,n,freq.QuadPart,begin,bound,exited);
    for(int i=1;i<15;i++) fprintf(stderr," %lld",record[i]);
    for(int i=0;i<4;i++) fprintf(stderr," %lld",marks[i]);
    fputc('\\n',stderr);
    fflush(stderr);
    result=n;''')])
    with (out/'sample.c').open('x', encoding='utf8') as stream:
        stream.write('''#include "lifecycle/child.h"
#include <unistd.h>
long long life_ticks[10];
static long long start,end,prior,through;
static int fd=-1;
void sample_open(void){fd=dup(1);}
void life_git_ready(void){life_ticks[4]=life_counter();}
void life_builtin_start(void){start=life_counter();prior=life_ticks[6];}
void life_builtin_end(void){if(!end){end=life_counter();through=life_ticks[6];}}
void life_finish(void){
    if(fd<0) return;
    life_builtin_end();
    long long data[15]={0x4e584754,life_ticks[0],life_ticks[3],life_ticks[4],start,end,
        life_counter(),life_ticks[6],life_ticks[7],life_ticks[8],life_ticks[9],prior,through,
        life_ticks[1],life_ticks[2]};
    int out=fd;
    fd=-1;
    (void)write(out,data,sizeof data);
}
''')


def build(root, lab, rsp, dest):
    import ctypes
    import subprocess
    import tempfile

    if ctypes.windll.shell32.IsUserAnAdmin() or not __debug__ or Path.cwd()!=root:
        raise ValueError("Run from the project root as a normal user")
    for path in (lab, rsp, dest, dest/'bin'):
        if not path.is_relative_to(root/'build') or path.resolve(strict=True)!=path:
            raise ValueError(path)
    if lab==dest or any((dest/'bin'/p).exists() for p in ('nxpool.exe','git.exe','git.nx.dll')):
        raise ValueError("Use a fresh private destination with an empty bin directory")
    obj = Path(tempfile.mkdtemp(dir=dest))
    generate(root,obj)
    inputs = []
    traced = set()
    for line in rsp.read_text(encoding='utf8').splitlines():
        path = Path(line.strip('"'))
        if path.name in ('git.obj','common-main.obj','common-exit.obj') and path.parent.name=='release':
            path = path.parent.parent/'work/obj'/path.name
            traced.add(path.name)
        if not path.is_relative_to(root/'build') or path.resolve(strict=True)!=path or path.stat().st_nlink!=1:
            raise ValueError(path)
        inputs.append(obj/'startup.obj' if path.name=='crt0.obj' else path)
    if len(traced)!=3 or inputs.count(obj/'startup.obj')!=1:
        raise ValueError("Expected a link-shared response file and traced upstream Git objects")
    args = obj/'git.rsp'
    args.write_text(''.join(f'"{path}"\n' for path in inputs),encoding='utf8')
    cc = ['clang','--driver-mode=cl','--target=x86_64-pc-windows-msvc','/nologo','/TC','/std:c17',
          '/O2','/W4','/WX','/utf-8','/GS','/guard:cf','/sdl','/clang:-fno-builtin','/D_WIN32_WINNT=0x0A00',
          '/DWIN32_LEAN_AND_MEAN','/DUNICODE','/D_UNICODE','/c','/Isrc','/Itests']
    def run(*cmd):
        subprocess.run(cmd,check=True,timeout=90)
    run(*cc,'/MD','/Isrc/daemon','/Fo'+str(obj/'native.obj'),obj/'native.c')
    run(*cc,'/MD','/Fo'+str(obj/'transport.obj'),'src/daemon/transport.c')
    run(*cc,'/MT','/DNATIVE','/Iinclude','/DNX_LIFE_TRACE','/Fo'+str(obj)+'\\',
        obj/'startup.c',obj/'sample.c','src/fs.c','src/runtime.c')
    exe = dest/'bin/git.exe'
    dll = dest/'bin/git.nx.dll'
    link = ['lld-link','/nologo','/wx','/incremental:no','/dynamicbase','/highentropyva','/nxcompat',
            '/guard:cf','/cetcompat','/subsystem:native','/nodefaultlib','/stack:8388608','/opt:ref','/threads:1',
            obj/'sample.obj',obj/'fs.obj',obj/'runtime.obj','@'+str(args)]
    run(*link,'/entry:entry','/out:'+str(exe))
    run(*link,'/dll','/noentry','/noimplib','/export:nx_tool_v1','/out:'+str(dll))
    run(sys.executable,'-B','tools/cross/pair.py',exe,dll)
    run('rustc','--edition=2024','-Copt-level=3','-Cpanic=abort','-Coverflow-checks=yes',
        '-Ccontrol-flow-guard=yes','-Clinker=lld-link.exe','-Clink-arg=/CETCOMPAT','-Clink-arg=/DYNAMICBASE',
        '-Clink-arg=/NXCOMPAT','-Clink-arg=/HIGHENTROPYVA','-Clink-arg=/threads:1',
        '-Clink-arg='+str(obj/'native.obj'),'-Clink-arg='+str(obj/'transport.obj'),
        '-ladvapi32','-lbcrypt','-lkernel32','-lntdll','-lmsvcrt','-o',dest/'bin/nxpool.exe','src/daemon/shared.rs')
    for name in ('nxworker.exe','fish.exe','fish.nx.dll','date.exe','date.nx.dll','ls.exe','ls.nx.dll','sleep.exe','sleep.nx.dll'):
        src = lab/'bin'/name
        if src.resolve(strict=True)!=src:
            raise ValueError(src)
        with (dest/'bin'/name).open('xb') as f:
            f.write(src.read_bytes())

def analyze(profile, log):
    import re
    import statistics as st
    commands = re.findall(r'^\s*\d+\s+(\d+) -+> (command git .*)$',profile,re.M)
    lines = log.splitlines()
    if len(commands)!=len(lines) or len(lines)!=8*(perf.WARMUP+perf.ROUNDS):
        raise ValueError('incomplete profile')
    rows = []
    expected = [(0,0),(3,0),(4,1),(5,0),(6,128),(7,0),(9,0),(10,0)]
    names = ['rev-parse --git-dir', 'diff --cached', 'rev-parse --verify', 'rev-list --left-right',
             'describe --tags', 'symbolic-ref --quiet', 'rev-parse --show-prefix', 'rev-parse --show-toplevel']
    for i, (line, (duration, cmd)) in enumerate(zip(lines, commands)):
        (query, code, freq, begin, bound, exited, entry, main, ready, start, end, finish,
         acquire, calls, metadata, stats, prior, through, fd, env, pair_start, pair_end,
         pinned, repository) = map(int, line.split()[1:])
        if (not line.startswith('stages ') or not cmd.startswith('command git ' + names[i%8])
                or (query,code) != expected[i%8] or freq <= 0):
            raise ValueError(line)
        if i < 8*perf.WARMUP:
            continue
        if not (begin <= pair_start <= pair_end <= pinned <= repository <= bound <= entry
                <= fd <= env <= main <= ready <= start <= end <= finish <= exited):
            raise ValueError(line)
        total = int(duration)/1000
        pairing = pair_end - pair_start
        times = [pairing, pinned-begin-pairing, repository-pinned, bound-repository, entry-bound,
                 main-entry, start-main, end-start, finish-end, exited-finish]
        durations = [t*1000/freq for t in times]
        rows.append([total, *durations, total-sum(durations), acquire*1000/freq, metadata*1000/freq,
                     calls, stats, prior*1000/freq, (through-prior)*1000/freq])
    print('id total pair pin repo bind load runtime setup builtin cleanup exit residual acquire metadata calls stats setup_acquire builtin_acquire')
    for i in range(9):
        part=rows[i::8] if i<8 else [[sum(col) for col in zip(*rows[j:j+8])] for j in range(0,len(rows),8)]
        for field, values in enumerate(zip(*part)):
            perf.series(f'Git stages {i} {field}', values)
    print('sample totals', [round(sum(x[0] for x in rows[j:j+8]),2) for j in range(0,len(rows),8)])

if __name__ == '__main__':
    root = Path(__file__).resolve().parents[2]
    if len(sys.argv)==5 and sys.argv[1]=='build':
        build(root,*(root/p for p in sys.argv[2:]))
    elif len(sys.argv)==4 and sys.argv[1]=='report':
        analyze(*(Path(p).read_text(encoding='utf8') for p in sys.argv[2:]))
    else:
        raise SystemExit("build LAB GIT_RSP DEST | report FISH_PROFILE DAEMON_STDERR")
