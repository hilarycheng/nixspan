#include <windows.h>
#include <winternl.h>
#include "trace.h"
#include "ids.h"
NTSYSAPI NTSTATUS NTAPI NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);
NTSYSAPI NTSTATUS NTAPI NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);

/* Single-threaded Native tool. No allocation, formatting or file I/O during measurement. */
typedef struct { NxTick count,total,self,nt; } Row;
static struct {
    char command[128];
    NxTick cycles,ticks,hz,errors;
    Row rows[NX_COUNT];
} report;
static NxSpan *current;
static NxTick calls;
static LARGE_INTEGER start,freq;
static NxTick nx_now(void)
{
    __builtin_ia32_lfence();
    NxTick t=__builtin_readcyclecounter();
    __builtin_ia32_lfence();
    return t;
}

void nx_start(void)
{
    ULONG_PTR mask=2;
    if(NtSetInformationThread((HANDLE)(LONG_PTR)-2,(THREADINFOCLASS)4,&mask,sizeof mask)) report.errors++;
    NtQueryPerformanceCounter(&start,&freq);
    report.cycles=nx_now();
}

void nx_command(int argc,char **argv)
{
    unsigned at=0;
    for(int i=0;i<argc && at<126;i++){
        if(i) report.command[at++]=' ';
        for(char *s=argv[i];*s && at<127;s++) report.command[at++]=*s;
    }
}

void nx_enter(NxSpan *s,unsigned id)
{
    s->id=id;
    s->parent=current;
    s->nested=0;
    s->calls=calls;
    if(id>=NX_FIRST_NT) calls++;
    current=s;
    s->start=nx_now();
}

void nx_leave(NxSpan *s)
{
    NxTick elapsed=nx_now()-s->start;
    Row *r=&report.rows[s->id];
    if(elapsed<s->nested || elapsed>100000000000ULL) report.errors++;
    r->count++;
    r->total+=elapsed;
    r->self+=elapsed-s->nested;
    r->nt+=calls-s->calls;
    current=s->parent;
    if(current) current->nested+=elapsed;
}

void nx_dump(void)
{
    while(current) nx_leave(current);
    report.cycles=nx_now()-report.cycles;
    LARGE_INTEGER end;
    NtQueryPerformanceCounter(&end,NULL);
    report.ticks=end.QuadPart-start.QuadPart;
    report.hz=freq.QuadPart;
    UNICODE_STRING path;
    RtlInitUnicodeString(&path,NX_OUTPUT);
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&path,.Attributes=OBJ_CASE_INSENSITIVE};
    IO_STATUS_BLOCK io;
    HANDLE h;
    if(NtCreateFile(&h,FILE_APPEND_DATA|SYNCHRONIZE,&oa,&io,NULL,0,FILE_SHARE_READ|FILE_SHARE_WRITE,
        FILE_OPEN,FILE_SYNCHRONOUS_IO_NONALERT|FILE_NON_DIRECTORY_FILE,NULL,0)==0){
        NtWriteFile(h,NULL,NULL,NULL,&io,&report,sizeof report,NULL,NULL);
        NtClose(h);
    }
}
