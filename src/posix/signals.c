/* Cooperative signals with inherited per-thread masks. No asynchronous
   call into a signal handler while the allocator or tty lock is held. */
#include <errno.h>
#include <limits.h>
#include <setjmp.h>
#include <signal.h>
#include <unistd.h>
#include "../core/notice.h"

int rt_job_pause(void);
int rt_job_group(pid_t,int);
int rt_job_continue(pid_t);
pid_t rt_job_tcgetpgrp(int,int);
int rt_job_tcsetpgrp(int,pid_t,int);
int rt_stop_child(pid_t,int);
int rt_notify_user(pid_t,int);
_Static_assert(SIGSTOP==19,"Native wait status ABI");

static struct sigaction action[NSIG];
unsigned *rt_blocked_signals(void);
#define blocked (*rt_blocked_signals())
static long long received;
long long rt_signals_received(void){return __atomic_load_n(&received,__ATOMIC_RELAXED);}
static int invalid(void){errno=EINVAL;return -1;}
static int valid(int n){return n>0 && n<NSIG;}
static unsigned bit(int n){return 1u<<n;}
static unsigned maskable(sigset_t set){return set & ~(1u|bit(SIGKILL)|bit(SIGSTOP));}
static int receive_signal(unsigned source)
{
    int n=source==RT_USER1?SIGUSR1:source==RT_USER2?SIGUSR2:SIGCHLD;
    if(action[n].sa_handler==SIG_IGN) return 0;
    int interrupt=!(blocked&bit(n));
    raise(n);
    return interrupt;
}

static int caught(int n)
{
    return action[n].sa_handler!=SIG_DFL && action[n].sa_handler!=SIG_IGN;
}
static void watch_signals(int changed)
{
    if(changed!=SIGCHLD && changed!=SIGUSR1 && changed!=SIGUSR2) return;
    unsigned mask=caught(SIGUSR1)?RT_USER1:0;
    if(caught(SIGUSR2)) mask|=RT_USER2;
    if(caught(SIGCHLD)){
        mask|=RT_CHILD;
        if(!(action[SIGCHLD].sa_flags&SA_NOCLDSTOP)) mask|=RT_CHILD_STOP;
    }
    rt_watch_signals(mask,receive_signal);
}
static int ttou_blocked(void)
{
    return (blocked&bit(SIGTTOU)) || action[SIGTTOU].sa_handler==SIG_IGN;
}
pid_t nx_tcgetpgrp(int fd)
{
    return rt_job_tcgetpgrp(fd,ttou_blocked());
}
int nx_tcsetpgrp(int fd,pid_t group)
{
    return rt_job_tcsetpgrp(fd,group,ttou_blocked());
}
int sigemptyset(sigset_t *s){if(!s) return invalid();*s=0;return 0;}
int sigfillset(sigset_t *s){if(!s) return invalid();*s=~1u;return 0;}
int sigaddset(sigset_t *s,int n){if(!s || !valid(n)) return invalid();*s|=bit(n);return 0;}
int sigdelset(sigset_t *s,int n){if(!s || !valid(n)) return invalid();*s&=~bit(n);return 0;}
int sigismember(const sigset_t *s,int n){return s && valid(n)?!!(*s&bit(n)):invalid();}
int sigpending(sigset_t *s){if(!s) return invalid();*s=rt_pending_signals;return 0;}

int sigaction(int n,const struct sigaction *in,struct sigaction *out)
{
    if(!valid(n)) return invalid();
    struct sigaction old=action[n];
    if(in){
        if(n==SIGKILL || n==SIGSTOP || in->sa_handler==SIG_ERR) return invalid();
        if(in->sa_flags & ~(SA_RESTART|SA_RESETHAND|SA_NOCLDSTOP|SA_NODEFER|SA_SIGINFO)){errno=ENOTSUP;return -1;}
        action[n]=*in;
        watch_signals(n);
        if(in->sa_handler==SIG_IGN) rt_pending_signals&=~bit(n);
    }
    if(out) *out=old;
    return 0;
}

nx_handler_t signal(int n,nx_handler_t handler)
{
    struct sigaction a={.sa_handler=handler},old;
    return sigaction(n,&a,&old)?SIG_ERR:old.sa_handler;
}

static void deliver(void)
{
    while(rt_pending_signals & ~blocked){
        int n=__builtin_ctz(rt_pending_signals & ~blocked);
        rt_pending_signals&=~bit(n);
        struct sigaction a=action[n];
        if(a.sa_handler==SIG_IGN) continue;
        if(a.sa_handler==SIG_DFL){
            if(n==SIGCHLD || n==SIGWINCH) continue;
            rt_exit_signal(n);
        }
        unsigned saved=blocked;
        if(a.sa_flags&SA_RESETHAND){
            action[n]=(struct sigaction){.sa_handler=SIG_DFL};
            watch_signals(n);
        }
        /* SA_NODEFER suppresses only the implicit block, never sa_mask. */
        blocked|=maskable(a.sa_mask|((a.sa_flags&SA_NODEFER)?0:bit(n)));
        __atomic_fetch_add(&received,1,__ATOMIC_RELAXED);
        if(a.sa_flags&SA_SIGINFO){
            siginfo_t info={n,0,0};
            a.sa_sigaction(n,&info,NULL);
        }else a.sa_handler(n);
        blocked=saved;
    }
}

int sigprocmask(int op,const sigset_t *in,sigset_t *out)
{
    unsigned old=blocked;
    if(in){
        if(op==SIG_BLOCK) blocked|=maskable(*in);
        else if(op==SIG_UNBLOCK) blocked&=~*in;
        else if(op==SIG_SETMASK) blocked=maskable(*in);
        else return invalid();
    }
    if(out) *out=old;
    if((old & ~blocked & bit(SIGCHLD)) && caught(SIGCHLD) && !(rt_pending_signals&bit(SIGCHLD))){
        int saved=errno;
        rt_wait_signal(RT_CHILD|RT_CHILD_STOP,0);
        errno=saved;
    }
    if(in) deliver();
    return 0;
}

int raise(int n)
{
    if(!valid(n)) return invalid();
    if(n==SIGSTOP) return rt_job_pause();
    if(n==SIGCONT || n==SIGTSTP || n==SIGTTOU || n==SIGTTIN){
        errno=ENOTSUP;
        return -1;
    }
    if(action[n].sa_handler!=SIG_IGN) rt_pending_signals|=bit(n);
    deliver();
    return 0;
}

void rt_sigpipe(void){raise(SIGPIPE);}

int killpg(pid_t group,int n)
{
    if(group<0 || n<0 || n>=NSIG) return invalid();
    if(n && n!=SIGCONT){errno=ENOTSUP;return -1;}
    pid_t self=getpgrp();
    if(self<0) return -1;
    if(!group) group=self;
    if(!n && group==self) return 0;
    return rt_job_group(group,n==SIGCONT);
}

int kill(pid_t id,int n)
{
    if(n<0 || n>=NSIG || id==INT_MIN) return invalid();
    if(!id || id<-1) return killpg(-id,n);
    if(id==getpid()) return n?raise(n):0;
    if(id>0 && (n==SIGUSR1 || n==SIGUSR2)){
        int result=rt_notify_user(id,n==SIGUSR2);
        if(result<0 && errno==ECHILD) errno=ESRCH;
        return result;
    }
    if(id>0 && (n==SIGCONT || n==SIGKILL || !n)){
        /* Only a recorded child can be killed. No PID lookup or job widening. */
        int result=n==SIGCONT?rt_job_continue(id):rt_stop_child(id,n);
        if(result<0 && errno==ECHILD) errno=ESRCH;
        return result;
    }
    errno=ENOTSUP;
    return -1;
}

int sigsuspend(const sigset_t *mask)
{
    if(!mask) return invalid();
    const unsigned old=blocked,temporary=maskable(*mask);
    blocked=temporary;
    if(rt_pending_signals & ~temporary) deliver();
    else{
        unsigned allow=0;
        if(!(temporary&bit(SIGUSR1))) allow|=RT_USER1;
        if(!(temporary&bit(SIGUSR2))) allow|=RT_USER2;
        if(!(temporary&bit(SIGCHLD))) allow|=RT_CHILD|RT_CHILD_STOP;
        if(rt_wait_signal(allow,1)<0){blocked=old;return -1;}
    }
    blocked=old;
    errno=EINTR;
    return -1;
}

int pause(void)
{
    /* Wait for a supported signal without changing the calling mask. */
    sigset_t mask=blocked;
    return sigsuspend(&mask);
}

_Noreturn void siglongjmp(sigjmp_buf state,int value)
{
    if(state->saved) blocked=maskable(state->mask);
    longjmp(state->jump,value);
}
