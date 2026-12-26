#pragma once
#include <config.h>
#include <stdio.h>
#include <signal.h>
#include <sys/select.h>
#include <termios.h>
#include <stb_sprintf.h>
#define OFF_STDERROR 1
#define OFF_STDIOLBF 1
#define _POSIX_VDISABLE 0
#define ECHOCTL 0x200u
#define TAB3 0x1800u
#define PRIO_PROCESS 0
#define snprintf stbsp_snprintf
#define vsnprintf stbsp_vsnprintf
#define strtof(s,e) ((float)strtod((s),(e)))
int usleep(unsigned);
int pselect(int,fd_set *,fd_set *,fd_set *,const struct timespec *,const sigset_t *);
int tcdrain(int);
int setpriority(int,unsigned,int);
FILE *popen(const char *,const char *);
int pclose(FILE *);
char *strtok(char *,const char *);
void *memccpy(void *,const void *,int,size_t);
int fscanf(FILE *,const char *,...);
