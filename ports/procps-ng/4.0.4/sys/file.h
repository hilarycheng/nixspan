#pragma once
#include <errno.h>
#include <fcntl.h>
#define LOCK_SH 1
#define LOCK_NB 4
#define EWOULDBLOCK EAGAIN
#define F_RDLCK 0
#define F_SETLK 6
struct flock {short l_type,l_whence;off_t l_start,l_len;pid_t l_pid;};
int flock(int,int);
