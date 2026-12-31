#pragma once
#include <stddef.h>
#include <sys/types.h>
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
pid_t fork(void);
pid_t getpid(void);
pid_t getppid(void);
pid_t getpgid(pid_t);
pid_t getpgrp(void);
pid_t setsid(void);
pid_t getsid(pid_t);
int setpgid(pid_t,pid_t);
pid_t tcgetpgrp(int);
int tcsetpgrp(int,pid_t);
_Noreturn void _exit(int status);
#include <stdlib.h>
#ifndef environ
#define environ (*__p__environ())
#endif
int setenv(const char *,const char *,int);
int unsetenv(const char *);
int execvp(const char *,char *const []);
int execve(const char *,char *const [],char *const []);
int pipe(int ends[2]);
int pipe2(int ends[2],int);
ssize_t read(int fd,void *buf,size_t count);
ssize_t write(int fd,const void *buf,size_t count);
int isatty(int);
char *ttyname(int);
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
int access(const char *,int);
int faccessat(int,const char *,int,int);
int eaccess(const char *,int);
int dup(int);
int dup2(int,int);
int close(int fd);
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif
ssize_t pread(int,void *,size_t,off_t);
ssize_t pwrite(int,const void *,size_t,off_t);
off_t lseek(int,off_t,int);
char *getcwd(char *,size_t);
/* Nixspan extension. One at the Native root, zero below it, -1 on error. */
int nixspan_cwd_is_root(void);
/* One-way path restriction for tools that manage their own installation. */
int nixspan_enter_user_prefix(void);
int nixspan_open_pinned(const char *);
int nixspan_check_replace(const char *);
int symlinkat(const char *,int,const char *);
int linkat(int,const char *,int,const char *,int);
int renameat(int,const char *,int,const char *);
ssize_t readlinkat(int,const char *,char *,size_t);
int symlink(const char *,const char *);
ssize_t readlink(const char *,char *,size_t);
int rmdir(const char *);
int link(const char *,const char *);
int fsync(int);
int fdatasync(int);
int ftruncate(int,off_t);
int unlink(const char *);
int unlinkat(int,const char *,int);
int rename(const char *,const char *);
int chown(const char *,uid_t,gid_t);
int lchown(const char *,uid_t,gid_t);
int fchown(int,uid_t,gid_t);
int fchdir(int);
int chdir(const char *);
#define HOST_NAME_MAX 255
int gethostname(char *,size_t);
int sethostname(const char *,size_t);
unsigned sleep(unsigned);
#define _SC_ARG_MAX 0
#define _SC_CLK_TCK 2
#define _SC_OPEN_MAX 4
#define _SC_NPROCESSORS_CONF 83
#define _SC_NPROCESSORS_ONLN 84
#define _SC_PAGESIZE 30
#define _SC_GETPW_R_SIZE_MAX 70
#define _SC_HOST_NAME_MAX 180
#define _POSIX_ARG_MAX 4096
long sysconf(int);
#define _SC_LOGIN_NAME_MAX 256
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
gid_t getegid(void);
