#pragma once
#include_next <sys/wait.h>
/* No wait reports for resumed processes. 0xffff denotes abnormal termination. */
#define WIFCONTINUED(s) ((void)(s),0)
pid_t wait(int *);
