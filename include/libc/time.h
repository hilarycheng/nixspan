#include <stddef.h>
#pragma once
#ifndef _TIME_T_DEFINED
typedef long long time_t;
#define _TIME_T_DEFINED
#endif
#ifndef _TIMESPEC_DEFINED
#define _TIMESPEC_DEFINED
struct timespec { time_t tv_sec; long tv_nsec; };
#endif
struct tm {
    int tm_sec,tm_min,tm_hour,tm_mday,tm_mon,tm_year;
    int tm_wday,tm_yday,tm_isdst;
    long tm_gmtoff;
    const char *tm_zone;
};
time_t time(time_t *);
void tzset(void);
struct tm *gmtime(const time_t *);
struct tm *gmtime_r(const time_t *,struct tm *);
struct tm *localtime_r(const time_t *,struct tm *);
struct tm *localtime(const time_t *);
time_t timegm(struct tm *);
time_t mktime(struct tm *);
char *strptime(const char *,const char *,struct tm *);
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
int clock_gettime(int,struct timespec *);
int clock_settime(int,const struct timespec *);
size_t strftime(char *restrict,size_t,const char *restrict,const struct tm *restrict);
