#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int poll_with_resize(struct pollfd *,nfds_t,int);

int select(int n,fd_set *reads,fd_set *writes,fd_set *except,struct timeval *timeout)
{
    if(n<0 || n>FD_SETSIZE){errno=EINVAL;return -1;}
    int ms=-1;
    if(timeout){
        if(timeout->tv_sec<0 || timeout->tv_usec<0 || timeout->tv_usec>=1000000){
            errno=EINVAL;return -1;
        }
        int extra=(timeout->tv_usec+999)/1000;
        if(timeout->tv_sec>(INT_MAX-extra)/1000){errno=EOVERFLOW;return -1;}
        ms=(int)timeout->tv_sec*1000+extra;
    }
    struct pollfd fds[FD_SETSIZE];
    unsigned count=0;
    for(int fd=0;fd<n;fd++){
        short events=0;
        if(reads && FD_ISSET(fd,reads)) events|=POLLIN;
        if(writes && FD_ISSET(fd,writes)) events|=POLLOUT;
        if(except && FD_ISSET(fd,except)) events|=POLLPRI;
        if(events) fds[count++]=(struct pollfd){fd,events,0};
    }
    if(poll_with_resize(fds,count,ms)<0) return -1;
    fd_set r={0},w={0},x={0};
    int ready=0;
    for(unsigned i=0;i<count;i++){
        const struct pollfd *p=fds+i;
        if(p->revents&POLLNVAL){errno=EBADF;return -1;}
        if((p->events&POLLIN) && (p->revents&(POLLIN|POLLHUP|POLLERR))){
            FD_SET(p->fd,&r);
            ready++;
        }
        if((p->events&POLLOUT) && (p->revents&(POLLOUT|POLLERR))){
            FD_SET(p->fd,&w);
            ready++;
        }
        if(p->events&p->revents&POLLPRI){
            FD_SET(p->fd,&x);
            ready++;
        }
    }
    if(reads) *reads=r;
    if(writes) *writes=w;
    if(except) *except=x;
    return ready;
}

/* Signal delivery in the native runtime is cooperative. */
int ppoll(struct pollfd *fds,nfds_t count,const struct timespec *t,const sigset_t *mask)
{
    int ms=-1;
    if(t){
        if(t->tv_nsec<0 || t->tv_nsec>=1000000000 || t->tv_sec<0){errno=EINVAL;return -1;}
        int extra=(int)((t->tv_nsec+999999)/1000000);
        ms=t->tv_sec>(INT_MAX-extra)/1000?INT_MAX:(int)t->tv_sec*1000+extra;
    }
    sigset_t saved;
    if(mask && sigprocmask(SIG_SETMASK,mask,&saved)) return -1;
    int rc=poll_with_resize(fds,count,ms);
    if(mask && sigprocmask(SIG_SETMASK,&saved,NULL)) return -1;
    return rc;
}

static int poll_with_resize(struct pollfd *fds,nfds_t count,int ms)
{
    struct sigaction action;
    struct winsize size;
    int rc,prior=errno;
    int watch=!sigaction(SIGWINCH,NULL,&action) && action.sa_handler!=SIG_DFL &&
              action.sa_handler!=SIG_IGN && isatty(0) && !ioctl(0,TIOCGWINSZ,&size);
    errno=prior;
    if(!watch) rc=poll(fds,count,ms);
    else{
        /* The console broker reports size on demand. Bound the polling
           interval only when an application registered a resize handler. */
        static unsigned dimensions;
        for(;;){
            unsigned next=((unsigned)size.ws_row<<16)|size.ws_col;
            unsigned previous=__atomic_exchange_n(&dimensions,next,__ATOMIC_RELAXED);
            if(previous && next!=previous){
                /* A masked resize stays pending until the caller restores the
                   signal mask. It must not interrupt a pselect or ppoll wait. */
                sigset_t mask;
                if(sigprocmask(SIG_SETMASK,NULL,&mask) || raise(SIGWINCH)) return -1;
                if(!sigismember(&mask,SIGWINCH)){
                    errno=EINTR;
                    return -1;
                }
            }
            int slice=ms<0 || ms>150?150:ms;
            rc=poll(fds,count,slice);
            if(rc || ms==slice) break;
            if(ms>0) ms-=slice;
            if(ioctl(0,TIOCGWINSZ,&size)){rc=-1;break;}
        }
    }
    return rc;
}
