#include <errno.h>
#include <sys/resource.h>
#include <sys/times.h>
#include <time.h>
#include <unistd.h>

int rt_process_ticks(void *,long long *,long long *);
long long rt_peak_rss(void *);
long long rt_signals_received(void);
static long long child_user,child_kernel,child_peak;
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
        child_user=child_kernel=child_peak=0;
        unavailable=0;
        return;
    }
    long long user,kernel;
    if(rt_process_ticks(child,&user,&kernel)){unavailable=1;return;}
    long long peak=rt_peak_rss(child);
    if(peak>child_peak) child_peak=peak;
    child_user+=user;
    child_kernel+=kernel;
}

static struct timeval to_timeval(long long ticks)
{
    return (struct timeval){ticks/10000000,(long)(ticks%10000000/10)};
}

int getrusage(int who,struct rusage *out)
{
    if(!out){errno=EFAULT;return -1;}
    long long user,kernel,peak,signals=0;
    if(who==RUSAGE_SELF){
        if(rt_process_ticks((void *)-1,&user,&kernel) ||
           (peak=rt_peak_rss((void *)-1))<0){errno=EIO;return -1;}
        signals=rt_signals_received();
    }else if(who==RUSAGE_CHILDREN){
        if(unavailable){errno=EIO;return -1;}
        user=child_user;kernel=child_kernel;peak=child_peak;
    }else{errno=EINVAL;return -1;}
    *out=(struct rusage){to_timeval(user),to_timeval(kernel),peak,signals};
    return 0;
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
