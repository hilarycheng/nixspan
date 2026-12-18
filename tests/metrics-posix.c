#include <time.h>
#include "summary.h"

uint64_t now_ns(void)
{
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts)) return 0;
    return (uint64_t)ts.tv_sec*1000000000+ts.tv_nsec;
}

int publish(const Samples *data)
{
    Samples result=*data;
#ifdef LIBC_BENCH
    summarize(&result,5);
#elif defined(FD_BENCH)
    summarize(&result,4);
#elif defined(PROCESS_BENCH)
    summarize(&result,3);
#elif defined(FS_BENCH)
    summarize(&result,2);
#elif defined(ALLOC_BENCH)
    summarize(&result,1);
#else
    summarize(&result,0);
#endif
    return fflush(stdout)!=0;
}
