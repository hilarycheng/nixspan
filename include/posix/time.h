#pragma once
#include_next <time.h>
int nanosleep(const struct timespec *,struct timespec *);
char *ctime(const time_t *);
char *ctime_r(const time_t *,char *);
