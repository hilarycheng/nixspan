#include <sys/time.h>
#include <errno.h>
#include <time.h>

__declspec(dllimport) long __stdcall NtQueryPerformanceCounter(long long *,long long *);
__declspec(dllimport) long __stdcall NtQueryTimerResolution(unsigned long *,unsigned long *,unsigned long *);

int clock_getres(clockid_t id,struct timespec *out)
{
    long long ns;
    if(id==CLOCK_MONOTONIC){
        long long ticks,frequency;
        if(NtQueryPerformanceCounter(&ticks,&frequency)<0 || frequency<=0){errno=EIO;return -1;}
        ns=1+999999999/frequency;
    }else if(id==CLOCK_REALTIME){
        unsigned long largest,smallest,current;
        if(NtQueryTimerResolution(&largest,&smallest,&current)<0 || !current){errno=EIO;return -1;}
        ns=current*100LL;
    }else{errno=EINVAL;return -1;}
    if(out) *out=(struct timespec){ns/1000000000,(long)(ns%1000000000)};
    return 0;
}

int gettimeofday(struct timeval *out,void *tz)
{
    struct timespec now;
    /* The obsolete timezone argument is unused, including on legacy callers. */
    (void)tz;
    if(!out){errno=EINVAL;return -1;}
    if(clock_gettime(CLOCK_REALTIME,&now)) return -1;
    out->tv_sec=now.tv_sec;
    out->tv_usec=now.tv_nsec/1000;
    return 0;
}
