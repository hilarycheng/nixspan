#pragma once
typedef unsigned long long rlim_t;
#define RLIMIT_FSIZE 1
#define RLIMIT_DATA 2
#define RLIMIT_STACK 3
#define RLIMIT_NPROC 6
#define RLIMIT_NOFILE 7
#define RLIM_INFINITY (~(rlim_t)0)
struct rlimit { rlim_t rlim_cur,rlim_max; };
int getrlimit(int,struct rlimit *);
