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
    summarize(&result);
    return fflush(stdout)!=0;
}
