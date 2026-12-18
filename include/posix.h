#pragma once
typedef int pid_t;
typedef long long ssize_t;
extern int nsh_errno;
#include <stddef.h>
#include <errno.h>
#undef errno
#define errno nsh_errno
enum { STDIN_FILENO=0,STDOUT_FILENO=1,STDERR_FILENO=2,WNOHANG=1 };
#define WIFEXITED(s) (((s)&127)==0)
#define WEXITSTATUS(s) (((s)>>8)&255)
pid_t fork(void);
pid_t getpid(void);
pid_t getppid(void);
pid_t waitpid(pid_t pid,int *status,int options);
_Noreturn void _exit(int status);
int pipe(int ends[2]);
ssize_t read(int fd,void *buf,size_t count);
ssize_t write(int fd,const void *buf,size_t count);
int close(int fd);
