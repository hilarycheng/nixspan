#pragma once
#include <sys/time.h>
#include <errno.h>

typedef unsigned int blksize_t;

/* GDBM offers an optional signal-based lock timeout. The SDK has no
   interval timers. Reject that mode without falling back to a blocking
   lock. Normal file locking and timed retries use the SDK unchanged. */
struct itimerval { struct timeval it_interval, it_value; };
#define ITIMER_REAL 0
static inline int setitimer(int timer, const struct itimerval *value, struct itimerval *old)
{
    (void)timer;
    (void)value;
    (void)old;
    errno = ENOTSUP;
    return -1;
}
