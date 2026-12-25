#include "session.h"
#include "metrics.h"
#include <fcntl.h>
NTSYSAPI NTSTATUS NTAPI NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);

#ifdef NATIVE
#include <errno.h>
size_t rt_heap_live(void);

Resources resources(void)
{
    Resources r={0};
    int saved=errno;
    long limit=sysconf(_SC_OPEN_MAX);
    if(limit<1 || limit>64 || NtQueryInformationProcess((HANDLE)(LONG_PTR)-1,
       (PROCESSINFOCLASS)20,&r.handles,sizeof r.handles,NULL)) _exit(97);
    r.allocations=rt_heap_live();
    for(int i=0;i<limit;i++) if(fcntl(i,F_GETFD)>=0) r.descriptors|=1ULL<<i;
    errno=saved;
    return r;
}

int resources_match(Resources before)
{
    Resources after=resources();
    return before.handles==after.handles && before.allocations==after.allocations &&
           before.descriptors==after.descriptors;
}
#endif

uint64_t now_ns(void)
{
    LARGE_INTEGER ticks,freq;
    if(NtQueryPerformanceCounter(&ticks,&freq)<0 || freq.QuadPart<=0) return 0;
    uint64_t n=ticks.QuadPart,f=freq.QuadPart;
    return n/f*1000000000+(n%f)*1000000000/f;
}

int publish(const Samples *data)
{
    Report *report=open_session(L"TEST_REPORT",sizeof(Report));
    if(report->owner!=(DWORD)getppid() || report->worker!=(DWORD)getpid()) return 7;
    for(int k=0;k<CASES;++k)
        for(int i=0;i<SAMPLES;++i)
            report->data.ns[k][i]=data->ns[k][i];
    report->complete=SAMPLES;
    return 0;
}
