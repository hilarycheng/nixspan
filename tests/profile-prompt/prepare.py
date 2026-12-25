"""Instrument private Nixspan sources only. Keep the installed tools intact."""
import json
from pathlib import Path
import shutil

lab = Path('build/flow').resolve()
src = lab/'src'
for name in ['bin','home','tmp','usr','etc']:
    if not (lab/name).exists():
        shutil.copytree(Path('build/newinstall')/name, lab/name)
shutil.copytree('src', src, dirs_exist_ok=True)

def edit(name, *pairs):
    p = src/name
    s = p.read_text()
    for a,b in pairs:
        if s.count(a)!=1:
            raise ValueError((name,a,s.count(a)))
        s=s.replace(a,b)
    p.write_text(s,newline='\n')

def before(key, mark):
    return key, f'FLOW({mark}); '+key

host = Path(__file__).with_name('host.h').read_text()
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
     before("BYTE req[536]",1),before('pipe=shared_fish_connect',2),
     ('NxLease r={0};','current->connected=tick(); NxLease r={0};'),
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
