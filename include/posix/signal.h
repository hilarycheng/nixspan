#pragma once
#include <sys/types.h>
typedef int sig_atomic_t;
union sigval { int sival_int; void *sival_ptr; };
#define SIGEV_SIGNAL 0
#define SIGEV_NONE 1
#define SIGEV_THREAD 2
struct sigevent {
    int sigev_notify,sigev_signo;
    union sigval sigev_value;
    void (*sigev_notify_function)(union sigval);
    void *sigev_notify_attributes;
};
typedef unsigned sigset_t;
typedef void (*nx_handler_t)(int);
#define SIG_ERR ((nx_handler_t)-1)
#define SIG_DFL ((nx_handler_t)0)
#define SIG_IGN ((nx_handler_t)1)
#define SIG_BLOCK 0
#define SIG_UNBLOCK 1
#define SIG_SETMASK 2
#define SIGHUP 1
#define SIGINT 2
#define SIGQUIT 3
#define SIGILL 4
#define SIGTRAP 5
#define SIGABRT 6
#define SIGBUS 7
#define SIGFPE 8
#define SIGKILL 9
#define SIGUSR1 10
#define SIGSEGV 11
#define SIGUSR2 12
#define SIGPIPE 13
#define SIGALRM 14
#define SIGTERM 15
#define SIGCHLD 17
#define SIGCONT 18
#define SIGSTOP 19
#define SIGTSTP 20
#define SIGTTIN 21
#define SIGTTOU 22
#define SIGURG 23
#define SIGXCPU 24
#define SIGXFSZ 25
#define SIGVTALRM 26
#define SIGPROF 27
#define SIGPOLL 29
#define SIGWINCH 28
#define SIGSYS 31
#define NSIG 32
#define SA_RESTART 1
#define SA_RESETHAND 2
#define SA_NOCLDSTOP 4
#define SA_NODEFER 8
#define SA_SIGINFO 16
typedef struct { int si_signo,si_errno,si_code; } siginfo_t;
typedef void (*nx_sigaction_t)(int,siginfo_t *,void *);
struct sigaction {
    union { nx_handler_t sa_handler; nx_sigaction_t sa_sigaction; };
    sigset_t sa_mask;
    int sa_flags;
};
nx_handler_t signal(int,nx_handler_t);
int raise(int);
int kill(pid_t,int);
int killpg(pid_t,int);
int sigemptyset(sigset_t *);
int sigfillset(sigset_t *);
int sigaddset(sigset_t *,int);
int sigdelset(sigset_t *,int);
int sigismember(const sigset_t *,int);
int sigaction(int,const struct sigaction *,struct sigaction *);
int sigprocmask(int,const sigset_t *,sigset_t *);
int sigpending(sigset_t *);
int sigsuspend(const sigset_t *);
