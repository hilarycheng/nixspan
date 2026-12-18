#include "session.h"
#include "metrics.h"
NTSYSAPI NTSTATUS NTAPI NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);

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
