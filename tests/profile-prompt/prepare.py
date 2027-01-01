"""Instrument private Nixspan sources only. Keep the installed tools intact."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import json
import os
import runpy
from pathlib import Path
import shutil

lx = os.getenv('NX_FLOW_H')=='1'
lab = Path('build/flow-h' if lx else 'build/flow').resolve()
src = lab/'src'
for name in ['bin','home','tmp','usr','etc']:
    if not (lab/name).exists():
        shutil.copytree(Path('build/newinstall')/name, lab/name)
shutil.copytree('src', src, dirs_exist_ok=True)

def edit(name, *pairs):
    p = src/name
    s = p.read_text(encoding='utf8')
    for a,b in pairs:
        if s.count(a)!=1:
            raise ValueError((name,a,s.count(a)))
        s=s.replace(a,b)
    p.write_text(s,encoding='utf8',newline='\n')

def before(key, mark):
    return key, f'FLOW({mark}); '+key

host = Path(__file__).with_name('host.h').read_text(encoding='utf8')
log = json.dumps(str(lab/'flow.bin'))
edit('win32-launch.c',
     ('struct Launch {',f'#define FLOW_LOG L{log}\n'+host+'\nstruct Launch {'),
     before('LIFE_POINT(9);',6),
     ('DWORD ns_wait(Launch *child)\n{','DWORD ns_wait(Launch *child)\n{\n    FLOW_WAIT();'),
     ('LIFE_POINT(10);','''LIFE_POINT(10);
#ifdef NX_POOL_CLIENT
            FLOW(16);
            for(int i=0;i<9;i++) current->time[7+i]=child->box->message.flow[i];
#endif'''),
     ('            return code;','            FLOW(17); return code;'))
edit('core/tool-client.h',
     before("BYTE req[536]",1),before('pipe=nx_session_connect',2),
     ('stage="claim";', 'current->connected=tick(); stage="claim";'),
     before('child->joined=child->leased',3),before('LaunchOffer offer=',4),
     ('*pid=(int)r.pid;', '''*pid=(int)r.pid;
    current->pid=r.pid;
    if(wcscpy_s(current->line,128,line)) abort();
    FLOW(5);'''))
# Extend only the private test mailbox. Rebuild both host and daemon.
edit('tty.h', ('LONG interrupt_group;', 'LONG interrupt_group; LONGLONG flow[9];'))
clock = '''
NTSYSAPI NTSTATUS NTAPI NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);
static inline LONGLONG timestamp(void){
    LARGE_INTEGER t={0};
    NtQueryPerformanceCounter(&t,NULL);
    return t.QuadPart;
}
extern LONGLONG ticks[9];
'''
(src/'flow.h').write_text(clock)
(src/'trace.c').write_text('#include <windows.h>\nLONGLONG ticks[9];\n')
edit('daemon/runner.c',('#include "core/tool-loader.h"','#include "flow.h"\n#include "core/tool-loader.h"'),
     ('NtClose(g.ready);','ticks[0]=timestamp(); NtClose(g.ready);'))
edit('core/tool-loader.h',('if(LdrLoadDll','ticks[1]=timestamp(); if(LdrLoadDll'),
     ('((void (__stdcall *)(HANDLE))entrypoint)(section);',
      '((void (__stdcall *)(HANDLE,LONGLONG,LONGLONG))entrypoint)(section,ticks[0],ticks[1]);'))
edit('startup.c',('#include "core/warm.h"','#include "core/warm.h"\n#include "flow.h"'),
     ('nx_tool_v1(HANDLE section)\n{','nx_tool_v1(HANDLE section,LONGLONG wake,LONGLONG load)\n{\n    ticks[0]=wake; ticks[1]=load;'),
     *((f'ENTRY_MARK({i});',f'ticks[{i+2}]=timestamp();') for i in range(4)),
     ('exit(main(argc,argv));','int result=main(argc,argv); ticks[6]=timestamp(); exit(result);'))
edit('tty.c',('static TtyPort port;', '''#include "flow.h"
void flow_exit(void){
    if(!message) return;
    ticks[8]=timestamp();
    for(int i=0;i<9;i++) message->flow[i]=ticks[i];
}
static TtyPort port;'''))
edit('runtime.c',('RtlExitUserProcess(rc&255);','void flow_exit(void); flow_exit(); RtlExitUserProcess(rc&255);'))
edit('convert.c',('void rt_stdio_finish(void);','void flow_leave(void); void flow_flush(void); void rt_stdio_finish(void);'),
     ('    while(callback_count)', '    flow_leave(); while(callback_count)'),
     ('    rt_stdio_finish();','    flow_flush(); rt_stdio_finish();'))
edit('tty.c',('void flow_exit(void){','''void flow_leave(void){if(!ticks[6]) ticks[6]=timestamp();}
void flow_flush(void){ticks[7]=timestamp();}
void flow_exit(void){'''))

if lx:
    # The Rust archive combines lazy-rust.py and rust.py. Recreate H here
    # before compiling Native modules, without changing any installed tree.
    libc=Path(__file__).parents[1]/'profile-libc'
    fs=src/'fs.c'
    text=runpy.run_path(str(libc/'compat.py'))['compat'](fs.read_text(encoding='utf8'),src,True)
    text=runpy.run_path(str(libc/'lx.py'))['lx'](text,src)
    fs.write_text(text,encoding='utf8',newline='\n')

    # Use the existing mailbox. No extra messages, handles or worker threads.
    edit('core/tool.h',('    HANDLE permit;', '    HANDLE permit;\n    LONGLONG lease[5];'))
    edit('daemon/lease.h',
         ('    if(!pool_alive(c)', '''    LARGE_INTEGER marks[5];
    QueryPerformanceCounter(&marks[0]);
    if(!pool_alive(c)'''),
         ('    if(!ticket.caller', '    QueryPerformanceCounter(&marks[1]);\n    if(!ticket.caller'),
         ('    BOOL git=', '    QueryPerformanceCounter(&marks[2]);\n    BOOL git='),
         ('    BYTE ack=0;', '    QueryPerformanceCounter(&marks[3]);\n    BYTE ack=0;'),
         ('       !shared_transfer(pipe,(BYTE *)&ticket', '''       !QueryPerformanceCounter(&marks[4])) goto done;
    for(int i=0;i<5;i++) box->lease[i]=marks[i].QuadPart;
    if(!shared_transfer(pipe,(BYTE *)&ticket'''))
    edit('core/tool-client.h',('    FLOW(4);','''    for(int i=0;i<5;i++) current->lease[i]=box->lease[i];
    FLOW(4);'''))
    edit('win32-launch.c',('    WCHAR line[128];','    WCHAR line[128];\n    LONGLONG lease[5],loaded;'),
         ('            FLOW(16);','            FLOW(16);\n            current->loaded=child->box->message.flow[9];'))
    edit('core/tool-loader.h',
         ('    ANSI_STRING symbol=', '    LONGLONG loaded=timestamp();\n    ANSI_STRING symbol='),
         ('(HANDLE,LONGLONG,LONGLONG))entrypoint)(section,ticks[0],ticks[1]);',
          '(HANDLE,LONGLONG,LONGLONG,LONGLONG))entrypoint)(section,ticks[0],ticks[1],loaded);'))
    edit('startup.c',('LONGLONG wake,LONGLONG load)\n{',
                      'LONGLONG wake,LONGLONG load,LONGLONG loaded)\n{\n    ticks[9]=loaded;'))
    for name in ('trace.c','flow.h'):
        edit(name,('ticks[9];','ticks[10];'))
    edit('tty.h',('flow[9];','flow[10];'))
    edit('tty.c',('i<9;i++) message->flow','i<10;i++) message->flow'))
