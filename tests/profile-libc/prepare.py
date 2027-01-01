"""Generate instrumented Nixspan sources inside a private Windows build tree."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import json
import re
import shutil
import os

root = Path.cwd()
out = root/'build/trace7'
tag = os.getenv('NX_TEST_VARIANT','')
if tag:
    if not re.fullmatch('(?:p?(?:[ABCEFGHIJKLM]|D0?)|t[HIJKLM])',tag):
        raise ValueError(tag)
    out = root/'build'/('abc-'+tag)
out.mkdir(exist_ok=True)
for sub in ("bin","etc","usr","home","tmp"):
    if not (out/sub).exists():
        shutil.copytree(root/"build/newinstall"/sub,out/sub)
src = out/'src'
shutil.copytree('src', src, dirs_exist_ok=True)
if tag:
    import runpy
    variant = runpy.run_path(str(Path(__file__).with_name("variants.py")))["variant"]
    fs = src/'fs.c'
    text = fs.read_text(encoding='utf8')
    if tag.endswith(('E','F','G','H','I','J','K','L','M')):
        text = runpy.run_path(str(Path(__file__).with_name('compat.py')))['compat'](text,src,tag.endswith(('F','G','H','I','J','K','L','M')))
        if tag.endswith('G'):
            text=runpy.run_path(str(Path(__file__).with_name('compat.py')))['shared'](text,src)
        if tag.endswith(('H','I','J','K','L','M')):
            text=runpy.run_path(str(Path(__file__).with_name('lx.py')))['lx'](text,src)
            if tag.endswith(('I','J','K','L','M')):
                changes=runpy.run_path(str(Path(__file__).with_name('lookup.py')))
                text=changes['lookup'](text)
                if tag.endswith(('J','K','L','M')):
                    text=changes['probe_missing'](text)
                if tag.endswith(('K','L','M')):
                    text=changes['access_missing'](text,os.getenv('NX_PROBE_EXE')=='1')
                if tag.endswith(('L','M')):
                    text=changes['effective'](text)
                if tag.endswith('M'):
                    text=changes['direct'](text)
    else:
        text = variant(text,tag.lstrip('p'))
    fs.write_text(text,encoding='utf8',newline='\n')
    if not tag.startswith(('p','t')):
        (src/'trace.c').write_text('typedef int NoTrace;\n')
        raise SystemExit(0)
for name in ['trace.h','trace.c']:
    shutil.copyfile(Path(__file__).with_name(name),src/name)
units = ('startup runtime io tty nxproc heap mapping fs env args exec string convert calendar '
         'identity fnmatch regex stream format').split()
files = [src/(name+'.c') for name in units] + list((src/'posix').glob('*.c'))
files += list((src/'core').glob('*.h'))
apis = {}
nt = {}
# Only definitions beginning at column zero. Do not rewrite prototypes.
definition = re.compile(r'^((?:[\w]+[ \t]+)+\**)(\w+)\s*\([^;{}#]*?\)\s*\{',re.M)
native = re.compile(r'\b(Nt[A-Z]\w*)\(')

def scope(m):
    prefix,name = m.groups()
    if (tag in ('pH','pI','pJ','pK','pL','pM','tH','tI','tJ','tK','tL','tM') and name=='follow_prefix') or tag and name in ('script_header','script_mode','ea_mode','legacy_header','ea_scan','ea_empty','ea_cached','ea_absent','ACQUIRE_IMPL','METADATA_IMPL'):
        apis.setdefault(name,len(apis))
        return m[0]+' NX_SPAN('+str(apis[name])+'); '
    if 'static' in prefix or name.startswith(('rt_', '__','nx_')) or name in ('entry','_errno'):
        return m[0]
    apis.setdefault(name,len(apis))
    return m[0]+' NX_SPAN('+str(apis[name])+'); '

def syscall(m):
    if m[1]=='NtCurrentTeb':
        return m[0]
    key=m[1]
    if key=="NtWaitForSingleObject" and "port." in m.string[m.end():m.end()+6]:
        key+="."+m.string[m.end()+5:].split(",")[0]
    if tag in ('pH','pI','pJ','pK','pL','pM','tH','tI','tJ','tK','tL','tM') and in_prefix and key=='NtOpenFile':
        key+='.follow_prefix'
    nt.setdefault(key,len(nt))
    if tag.startswith('t') and m[1] in ('NtOpenFile','NtCreateFile','NtQueryInformationByName'):
        return 'NX_PATH_'+m[1]+'(NX_FIRST_NT+'+str(nt[key])+','
    return 'NX_NT(NX_FIRST_NT+'+str(nt[key])+','+m[1]+','

for f in files:
    text=f.read_text(encoding='utf8')
    if f.suffix=='.c':
        text=definition.sub(scope,text)
    lines=[]
    in_prefix=False
    for line in text.splitlines(keepends=True):
        if line.startswith('static int follow_prefix('):
            in_prefix=True
        elif line.startswith('}'):
            in_prefix=False
        if not re.search(r'\b(?:API|NTAPI|NTSYSAPI|__stdcall)\b',line):
            line=native.sub(syscall,line)
        lines.append(line)
    text=''.join(lines)
    if f.name=='startup.c':
        text=text.replace('ENTRY_MARK(0);','nx_start(); ENTRY_MARK(0);').replace('exit(main(argc,argv));','nx_command(argc,argv); exit(main(argc,argv));')
    if f.name=='runtime.c':
        text=text.replace('RtlExitUserProcess(rc&255);','nx_dump(); RtlExitUserProcess(rc&255);')
    if f.suffix=='.c':
        text='#include "trace.h"\n#include "ids.h"\n'+text
    f.write_text(text,encoding='utf8',newline='\n')
names=list(apis)+list(nt)
(out/'names.json').write_text(json.dumps(names))
log=out/'trace.bin'
log.touch()
(src/'ids.h').write_text(f'#define NX_FIRST_NT {len(apis)}\n#define NX_COUNT {len(names)}\n#define NX_OUTPUT L'+json.dumps('\\??\\'+str(log))+'\n')
print(len(apis),len(nt))
if tag in ('pF','pG','pH','pI','pJ','pK','pL','pM','tH','tI','tJ','tK','tL','tM'):
    # Reject any sample that reads ordinary file content under a stat family call.
    cond=' || '.join(f'p->id=={apis[key]}' for key in ('stat','lstat','fstatat','fstat'))
    trace=src/'trace.c'
    hook=f'''    if(id==NX_FIRST_NT+{nt["NtReadFile"]}){{
        for(NxSpan *p=current;p;p=p->parent)
            if({cond}){{report.errors++;break;}}
    }}
'''
    text=trace.read_text(encoding='utf8')
    assert text.count('    s->id=id;')==1
    trace.write_text(text.replace('    s->id=id;',hook+'    s->id=id;'),encoding='utf8',newline='\n')

if tag.startswith('t'):
    here=Path(__file__).parent
    with (src/'trace.h').open('a') as f:
        f.write('\n'+(here/'path-macros.inc').read_text())
    text=(src/'trace.c').read_text()
    text=text.replace('    Row rows[NX_COUNT];','''    Row rows[NX_COUNT];
    ULONG events,pad;
    struct {
        NxTick elapsed,root;
        ULONG nt,caller,status,access,how,options,length,line;
        char function[48];
        WCHAR path[384];
    } event[256];''')
    (src/'trace.c').write_text(text+(here/'path-log.inc').read_text(),newline='\n')
