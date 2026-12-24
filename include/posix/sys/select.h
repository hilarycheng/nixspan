#pragma once
#include <sys/time.h>

/* Keep the bitmap in sync with the runtime descriptor table. */
#define FD_SETSIZE 32
typedef struct { unsigned bits; } fd_set;
#define FD_ZERO(s) ((void)((s)->bits=0))
#define FD_SET(n,s) ((void)((s)->bits|=1u<<(n)))
#define FD_CLR(n,s) ((void)((s)->bits&=~(1u<<(n))))
#define FD_ISSET(n,s) (((s)->bits & (1u<<(n)))!=0)
int select(int,fd_set *,fd_set *,fd_set *,struct timeval *);
