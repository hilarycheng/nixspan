#pragma once
#include <signal.h>
union sigval {int sival_int;void *sival_ptr;};
int sigqueue(pid_t,int,union sigval);
int usleep(unsigned);
pid_t getsid(pid_t);
