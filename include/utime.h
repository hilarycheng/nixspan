#pragma once
#include <time.h>
struct utimbuf { time_t actime,modtime; };
int utime(const char *,const struct utimbuf *);
