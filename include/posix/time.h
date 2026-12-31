#pragma once
#include_next <time.h>
#include <sys/times.h>
typedef int clockid_t;
typedef struct nx_timer *timer_t;
struct sigevent;
struct itimerspec { struct timespec it_interval, it_value; };
#define TIMER_ABSTIME 1
int timer_create(clockid_t,const struct sigevent *,timer_t *);
int timer_settime(timer_t,int,const struct itimerspec *,struct itimerspec *);
int timer_gettime(timer_t,struct itimerspec *);
int timer_delete(timer_t);
#define CLOCKS_PER_SEC 1000000L
clock_t clock(void);
int clock_getres(clockid_t,struct timespec *);
int nanosleep(const struct timespec *,struct timespec *);
char *ctime(const time_t *);
char *ctime_r(const time_t *,char *);
