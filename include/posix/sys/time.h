#pragma once
#include <time.h>
struct timeval { time_t tv_sec; long tv_usec; };
struct itimerval { struct timeval it_interval, it_value; };
#define ITIMER_REAL 0
int setitimer(int,const struct itimerval *,struct itimerval *);
int gettimeofday(struct timeval *,void *);
int utimes(const char *,const struct timeval [2]);

#define timerclear(t) ((void)(*(t)=(struct timeval){0,0}))
#define timerisset(t) ((t)->tv_sec!=0 || (t)->tv_usec!=0)
#define timercmp(a,b,op) ((a)->tv_sec==(b)->tv_sec ? \
    (a)->tv_usec op (b)->tv_usec : (a)->tv_sec op (b)->tv_sec)
static inline void timeradd(const struct timeval *a,const struct timeval *b,struct timeval *out)
{
    struct timeval t={a->tv_sec+b->tv_sec,a->tv_usec+b->tv_usec};
    if(t.tv_usec>=1000000){t.tv_usec-=1000000;++t.tv_sec;}
    *out=t;
}
static inline void timersub(const struct timeval *a,const struct timeval *b,struct timeval *out)
{
    struct timeval t={a->tv_sec-b->tv_sec,a->tv_usec-b->tv_usec};
    if(t.tv_usec<0){t.tv_usec+=1000000;--t.tv_sec;}
    *out=t;
}
