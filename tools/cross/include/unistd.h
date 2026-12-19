#pragma once
#include_next <unistd.h>
int setuid(uid_t);
int setgid(gid_t);
#define alarm nx_alarm
unsigned nx_alarm(unsigned);
char *ttyname(int);
#define read nx_read
ssize_t nx_read(int,void *,size_t);
