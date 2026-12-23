#pragma once
typedef unsigned fd_set;
#define FD_ZERO(set) (*(set)=0)
#define FD_SET(fd,set) (*(set)|=1u<<(fd))
int pselect(int,fd_set *,fd_set *,fd_set *,const struct timespec *,const sigset_t *);
