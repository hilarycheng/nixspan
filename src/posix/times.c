#include <errno.h>
#include <sys/times.h>
#include <time.h>
#include <unistd.h>

int rt_process_ticks(void *,long long *,long long *);
static long long child_user,child_kernel;
static int unavailable;

clock_t clock(void)
{
    long long user,kernel;
    if(rt_process_ticks((void *)-1,&user,&kernel) || user<0 || kernel<0){
        errno=EIO;
        return (clock_t)-1;
    }
    /* Convert 100 ns process ticks to POSIX microseconds. */
    return (clock_t)(((unsigned long long)user+kernel)/10);
}

/* Use the retained handle only while waitpid owns it. Accumulate in NT
   units so many short children do not round down to zero individually. */
void rt_child_times(void *child)
{
    if(!child){
        child_user=child_kernel=0;
        unavailable=0;
        return;
    }
    long long user,kernel;
    if(rt_process_ticks(child,&user,&kernel)){unavailable=1;return;}
    child_user+=user;
    child_kernel+=kernel;
}

clock_t times(struct tms *out)
{
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC,&now)) return -1;
    long rate=sysconf(_SC_CLK_TCK);
    if(rate<=0) return -1;
    if(out){
        long long user,kernel;
        if(unavailable || rt_process_ticks((void *)-1,&user,&kernel)){errno=EIO;return -1;}
        long scale=10000000/rate;
        *out=(struct tms){user/scale,kernel/scale,child_user/scale,child_kernel/scale};
    }
    return now.tv_sec*rate+now.tv_nsec/(1000000000/rate);
}
