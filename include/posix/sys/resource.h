#pragma once
#include_next <sys/resource.h>
#define RLIMIT_CORE 4
int setrlimit(int,const struct rlimit *);
