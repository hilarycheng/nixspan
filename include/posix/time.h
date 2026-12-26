#pragma once
#include_next <time.h>
#include <sys/times.h>
typedef int clockid_t;
#define CLOCKS_PER_SEC 1000000L
clock_t clock(void);
int clock_getres(clockid_t,struct timespec *);
int nanosleep(const struct timespec *,struct timespec *);
char *ctime(const time_t *);
char *ctime_r(const time_t *,char *);
