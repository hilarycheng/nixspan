/* Cooperative signals for a single-threaded Native process. No asynchronous
   call into a signal handler while the allocator or tty lock is held. */
#include <errno.h>
#include <limits.h>
#include <setjmp.h>
#include <signal.h>
#include <unistd.h>

int rt_job_pause(void);
int rt_job_group(pid_t,int);
int rt_job_continue(pid_t);
int rt_job_tcsetpgrp(int,pid_t,int);
int rt_stop_child(pid_t,int);
int rt_notify_user(pid_t,int);
void rt_watch_user(unsigned,int (*)(int));
_Static_assert(SIGSTOP==19,"Native wait status ABI");

static struct sigaction action[NSIG];
static sigset_t blocked,pending;
static int invalid(void){errno=EINVAL;return -1;}
static int valid(int n){return n>0 && n<NSIG;}
static unsigned bit(int n){return 1u<<n;}
static unsigned maskable(sigset_t set){return set & ~(1u|bit(SIGKILL)|bit(SIGSTOP));}
static int receive_user(int index)
{
    int n=index?SIGUSR2:SIGUSR1;
    if(action[n].sa_handler==SIG_IGN) return 0;
    int interrupt=!(blocked&bit(n));
    raise(n);
    return interrupt;
}

static void watch_users(void)
{
    nx_handler_t first=action[SIGUSR1].sa_handler,second=action[SIGUSR2].sa_handler;
    unsigned mask=(first!=SIG_DFL && first!=SIG_IGN)?1u:0u;
    if(second!=SIG_DFL && second!=SIG_IGN) mask|=2u;
    rt_watch_user(mask,receive_user);
}
int nx_tcsetpgrp(int fd,pid_t group)
{
    int allowed=(blocked&bit(SIGTTOU)) || action[SIGTTOU].sa_handler==SIG_IGN;
    return rt_job_tcsetpgrp(fd,group,allowed);
}
int sigemptyset(sigset_t *s){if(!s) return invalid();*s=0;return 0;}
int sigfillset(sigset_t *s){if(!s) return invalid();*s=~1u;return 0;}
int sigaddset(sigset_t *s,int n){if(!s || !valid(n)) return invalid();*s|=bit(n);return 0;}
int sigdelset(sigset_t *s,int n){if(!s || !valid(n)) return invalid();*s&=~bit(n);return 0;}
int sigismember(const sigset_t *s,int n){return s && valid(n)?!!(*s&bit(n)):invalid();}
int sigpending(sigset_t *s){if(!s) return invalid();*s=pending;return 0;}

int sigaction(int n,const struct sigaction *in,struct sigaction *out)
{
    if(!valid(n)) return invalid();
    struct sigaction old=action[n];
    if(in){
        if(n==SIGKILL || n==SIGSTOP || in->sa_handler==SIG_ERR) return invalid();
        /* Cooperative stops already report only through waitpid(WUNTRACED). */
        if(in->sa_flags & ~(SA_RESTART|SA_RESETHAND|SA_NOCLDSTOP)){errno=ENOTSUP;return -1;}
        action[n]=*in;
        if(n==SIGUSR1 || n==SIGUSR2) watch_users();
        if(in->sa_handler==SIG_IGN) pending&=~bit(n);
    }
    if(out) *out=old;
    return 0;
}

nx_handler_t signal(int n,nx_handler_t handler)
{
    struct sigaction a={handler,0,0},old;
    return sigaction(n,&a,&old)?SIG_ERR:old.sa_handler;
}

static void deliver(void)
{
    while(pending & ~blocked){
        int n=__builtin_ctz(pending & ~blocked);
        pending&=~bit(n);
        struct sigaction a=action[n];
        if(a.sa_handler==SIG_IGN) continue;
        if(a.sa_handler==SIG_DFL){
            if(n==SIGCHLD || n==SIGWINCH) continue;
            _exit(128+n);
        }
        unsigned saved=blocked;
        if(a.sa_flags&SA_RESETHAND){
            action[n]=(struct sigaction){.sa_handler=SIG_DFL};
            if(n==SIGUSR1 || n==SIGUSR2) watch_users();
        }
        blocked|=maskable(a.sa_mask|bit(n));
        a.sa_handler(n);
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
    if(action[n].sa_handler!=SIG_IGN) pending|=bit(n);
    deliver();
    return 0;
}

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
    if(id>0 && (n==SIGCONT || !n)){
        int result=n?rt_job_continue(id):rt_stop_child(id,0);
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
    if(!(pending & ~temporary)){errno=ENOTSUP;return -1;}
    blocked=temporary;
    deliver();
    blocked=old;
    errno=EINTR;
    return -1;
}

_Noreturn void siglongjmp(sigjmp_buf state,int value)
{
    if(state->saved) blocked=maskable(state->mask);
    longjmp(state->jump,value);
}
