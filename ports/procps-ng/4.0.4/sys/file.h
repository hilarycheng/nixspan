#pragma once
#include <errno.h>
#include <fcntl.h>
#define LOCK_SH 1
#define LOCK_NB 4
#define EWOULDBLOCK EAGAIN
int flock(int,int);
