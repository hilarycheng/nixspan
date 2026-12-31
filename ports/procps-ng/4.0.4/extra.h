#pragma once
#include <signal.h>
int sigqueue(pid_t,int,union sigval);
int usleep(unsigned);
/* pgrep -s filters the Windows session ID in the process snapshot.
   The SDK getsid() instead reports the calling terminal's POSIX session. */
pid_t nx_procps_getsid(pid_t);
#define getsid nx_procps_getsid
