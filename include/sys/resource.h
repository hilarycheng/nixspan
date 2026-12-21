#pragma once
typedef unsigned long long rlim_t;
#define RLIMIT_NOFILE 7
#define RLIM_INFINITY (~(rlim_t)0)
struct rlimit { rlim_t rlim_cur,rlim_max; };
int getrlimit(int,struct rlimit *);
