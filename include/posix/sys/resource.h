#pragma once
#include_next <sys/resource.h>
#include <sys/time.h>
#define RLIMIT_CORE 4
#define RUSAGE_SELF 0
#define RUSAGE_CHILDREN (-1)
struct rusage {
    struct timeval ru_utime,ru_stime;
    long long ru_maxrss,ru_nsignals;
};
int getrusage(int,struct rusage *);
int setrlimit(int,const struct rlimit *);
