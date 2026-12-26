#pragma once
#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>
#include <signal.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <direct.h>
typedef unsigned uid_t,gid_t;
struct passwd {char *pw_name,*pw_dir; uid_t pw_uid;};
struct passwd *getpwnam(const char *),*getpwuid(uid_t);
struct sigaction {void (*sa_handler)(int); int sa_flags,sa_mask;};
#define sigemptyset(p) (*(p)=0)
#define SA_NODEFER 0
#define SA_RESETHAND 0
#define SIGBUS 7
#define SIGSYS 12
#define SIGPIPE 13
#define SIGCHLD 17
#define SIGQUIT 3
#define SIGUSR1 10
#define SIGUSR2 14
#define PRIO_PROCESS 0
#define O_NOCTTY 0
#define O_NOFOLLOW 0
#define O_NONBLOCK 0
#define F_SETFL 0
#define WNOHANG 1
#define NCURSES_MOUSE_VERSION 1
#define mkdir(p,m) _mkdir(p)
#define localtime_r(t,b) (localtime_s(b,t)?NULL:(b))
#define realpath(p,b) _fullpath(b,p,260)
#define tputs(a,b,c) ((void)0)
static char *enter_ca_mode,*exit_ca_mode;
#include <sys/time.h>
#define WIN32_LEAN_AND_MEAN
#define DATE OLE_DATE
#include <winsock2.h>
#include <tlhelp32.h>
#include <psapi.h>
#undef DATE

#include <string.h>
#include <stdio.h>
#if defined(__MINGW32__) && defined(__clang__)
#define vasprintf __mingw_vasprintf
#endif
static inline char *stpcpy(char *dst,const char *src){
    size_t n=strlen(src); memcpy(dst,src,n+1); return dst+n;
}
static inline char *nx_strndup(const char *src,size_t max){
    size_t n=strnlen(src,max); char *dst=malloc(n+1);
    if(dst){memcpy(dst,src,n); dst[n]=0;} return dst;
}
#define strndup nx_strndup
static inline char *strcasestr(const char *src,const char *part){
    size_t n=strlen(part);
    while(*src && _strnicmp(src,part,n)) ++src;
    return *src || !n?(char *)src:NULL;
}
static inline int nx_unavailable(void){errno=ENOSYS;return -1;}
/* PDCurses handles the keyboard. POSIX child tracing and process control
   are unavailable in this read-only backend. */
#define define_key(...) ERR
#define fork() nx_unavailable()
#define pipe(...) nx_unavailable()
#define fcntl(...) nx_unavailable()
#define dirfd(...) nx_unavailable()
#define waitpid(...) nx_unavailable()
#define WIFEXITED(s) 0
#define WEXITSTATUS(s) (-1)
#define WIFSIGNALED(s) 0
#define getuid() 1
#define geteuid() getuid()
#define kill(...) nx_unavailable()
#define getpriority(...) nx_unavailable()
#define setpriority(...) nx_unavailable()
#define strsignal(s) "signal"
static inline int sigaction(int sig,const struct sigaction *act,struct sigaction *old){
    if(sig!=SIGABRT && sig!=SIGSEGV && sig!=SIGILL && sig!=SIGFPE) return nx_unavailable();
    void (*previous)(int)=signal(sig,act->sa_handler);
    if(old) old->sa_handler=previous;
    return previous==SIG_ERR?-1:0;
}
