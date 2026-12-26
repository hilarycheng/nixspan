#pragma once
#include <time.h>
struct timeval { time_t tv_sec; long tv_usec; };
int gettimeofday(struct timeval *,void *);
int utimes(const char *,const struct timeval [2]);
