#pragma once
#include_next <sys/types.h>
#include <sys/times.h>
#include <sys/time.h>
typedef long long blkcnt_t;
typedef long long blksize_t;
typedef unsigned int id_t;
typedef unsigned int useconds_t;
typedef long suseconds_t;
typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;
typedef char *caddr_t;
typedef unsigned long long fsblkcnt_t;
/* Keep the bitmap in sync with the runtime descriptor table. */
#define FD_SETSIZE 32
typedef struct { unsigned bits; } fd_set;
int select(int,fd_set *,fd_set *,fd_set *,struct timeval *);
#define FD_ZERO(s) ((void)((s)->bits=0))
#define FD_SET(n,s) ((void)((s)->bits|=1u<<(n)))
#define FD_CLR(n,s) ((void)((s)->bits&=~(1u<<(n))))
#define FD_ISSET(n,s) (((s)->bits & (1u<<(n)))!=0)
