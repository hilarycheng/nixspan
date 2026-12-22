#include <windows.h>
#include <process.h>
#include <stdlib.h>
#include "pool-clock.h"

static ChildClock times;
static HANDLE output;
static DWORD method;

static long long now(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

#define WORKER_MARK(field) (times.field=now())
#define WORKER_RESULT(d) do{output=(d)->output;method=(d)->exit_mode;}while(0)
#define wmain measured_worker
#include "worker.c"
#undef wmain

static void report(void)
{
    if(!output) return;
    DWORD sent;
    WORKER_MARK(leaving);
    if(!WriteFile(output,&times,sizeof times,&sent,NULL) || sent!=sizeof times) ExitProcess(125);
}

static void returning(void)
{
    if(!method) report();
}

int wmain(int argc,WCHAR **argv)
{
    if(atexit(returning)) return 125;
    int rc=measured_worker(argc,argv);
    WORKER_MARK(returned);
    if(method==1 || method==2){
        if(method==2) _cexit();
        report();
        ExitProcess((UINT)rc);
    }
    return rc;
}
