#pragma once
#include_next <unistd.h>
#define _POSIX_VDISABLE 0xff
/* The Native runtime exports the variable itself. The CRT accessor macro
   also expands unrelated tags such as "struct environ". */
#undef environ
extern char **environ;
int getpagesize(void);
int getdtablesize(void);
void closefrom(int);
int usleep(useconds_t);
int pause(void);
int execl(const char *,const char *,...);
int execlp(const char *,const char *,...);
int setuid(uid_t);
int setgid(gid_t);
int getgroups(int,gid_t *);
int chroot(const char *);
#define fork rt_job_fork
pid_t rt_job_fork(void);
/* Main thread only. The child must call execve or _exit after fd setup. */
pid_t nx_fork_exec(void);
#define tcgetpgrp nx_tcgetpgrp
pid_t nx_tcgetpgrp(int);
#define tcsetpgrp nx_tcsetpgrp
int nx_tcsetpgrp(int,pid_t);
#define alarm nx_alarm
unsigned nx_alarm(unsigned);
int nice(int);
char *getlogin(void);
char *getpass(const char *);
#define read nx_read
ssize_t nx_read(int,void *,size_t);
int execv(const char *,char *const []);
int getpeereid(int,uid_t *,gid_t *);
int fchownat(int,const char *,uid_t,gid_t,int);
int seteuid(uid_t);
int setegid(gid_t);
