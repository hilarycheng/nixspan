#pragma once
#include <sys/types.h>
int select(int,fd_set *,fd_set *,fd_set *,struct timeval *);
