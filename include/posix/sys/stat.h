#pragma once
#include_next <sys/stat.h>
#define S_IRWXU 0700
#define S_IRWXG 0070
#define S_IRWXO 0007
int fchmod(int,mode_t);
int fchmodat(int,const char *,mode_t,int);
