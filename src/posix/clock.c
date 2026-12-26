#include <sys/time.h>
#include <errno.h>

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
