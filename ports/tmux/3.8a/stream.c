#include "stream.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/random.h>
#include <unistd.h>
#include <event.h>

struct terminal nx_terminals[NX_OPEN_MAX];

static int reject(int error){errno=error;return -1;}

static int relay_end(int attach,int terminal,unsigned char *ticket)
{
    int fd=socket(AF_UNIX,SOCK_STREAM,0);
    if(fd<0) return -1;
    if(fd<NX_OPEN_MAX && (attach || getrandom(ticket,16,0)==16) &&
       !rt_tcp_control(fd,attach?20:19,terminal,ticket,16)) return fd;
    int saved=fd>=NX_OPEN_MAX?EMFILE:errno;
    close(fd);
    return reject(saved);
}

/* The first server connection precedes listen(). Give imsg the same
   stream semantics here as for later clients. Jobs retain native pipes. */
int nx_control_pair(int family,int type,int protocol,int pair[2])
{
    if(family!=AF_UNIX || type!=SOCK_STREAM || protocol || !pair) return reject(EINVAL);
    unsigned char ticket[16];
    int first=relay_end(0,0,ticket);
    if(first<0) return -1;
    int second=relay_end(1,0,ticket);
    if(second<0){
        int saved=errno;
        close(first);
        return reject(saved);
    }
    pair[0]=first;
    pair[1]=second;
    return 0;
}

typedef struct {
    int fd,local,raw;
    struct termios saved;
    struct winsize size;
    struct event timer;
    unsigned char pending[128];
    size_t count;
    unsigned tick;
} Relay;
static Relay relay={.fd=-1,.local=-1};
static int cleanup_registered;

static int output(Relay *r)
{
    char data[4096];
    for(int i=0;i<16;i++){
        ssize_t n=read(r->fd,data,sizeof data);
        if(n<0 && errno==EAGAIN) return 0;
        if(n<=0) return -1;
        for(ssize_t at=0;at<n;){
            ssize_t done=write(r->local,data+at,(size_t)(n-at));
            if(done<=0) return -1;
            at+=done;
        }
    }
    return 0;
}

static void release(Relay *r)
{
    if(r->fd<0) return;
    if(r->raw) tcsetattr(r->local,TCSANOW,&r->saved);
    close(r->fd);
    if(r->local>=0) close(r->local);
    *r=(Relay){.fd=-1,.local=-1};
}

static void finish_relay(void)
{
    if(relay.fd>=0) (void)output(&relay);
    release(&relay);
}

static int set_raw(Relay *r,int raw)
{
    if(raw==r->raw) return 0;
    struct termios t=r->saved;
    if(raw){
        t.c_iflag=t.c_oflag=t.c_lflag=0;
        t.c_cflag=CS8;
        t.c_cc[VMIN]=1;
        t.c_cc[VTIME]=0;
    }
    /* Wait for previous foreground output before acquiring raw input.
       The launcher restores this mode even if the client crashes. */
    if(tcsetattr(r->local,raw?TCSADRAIN:TCSANOW,&t)) return -1;
    r->raw=raw;
    return 0;
}

/* Only the client touches its own Windows console. A bounded timer runs
   in tmux's existing event loop. There is no helper process or worker. */
static void forward(int unused,short events,void *arg)
{
    (void)unused;(void)events;
    Relay *r=arg;
    int ready=rt_tcp_control(r->fd,22,POLLIN|POLLOUT,NULL,0);
    if(ready<0 || ((ready&POLLIN) && output(r)) || (ready&POLLHUP) ||
       set_raw(r,!!(ready&32))) goto done;
    if((ready&POLLOUT) && r->raw){
        /* The Windows raw reader returns one Unicode scalar per call.
           Drain the ready burst before publishing it. Sending ESC, O and Q
           separately can make tmux interpret F2 as Alt+O followed by Q.
           Never wait for another byte or overwrite an unsent suffix. */
        if(!r->count){
            for(int i=0;i<32 && sizeof r->pending-r->count>=4;i++){
                struct pollfd p={r->local,POLLIN,0};
                if(poll(&p,1,0)<=0 || !(p.revents&POLLIN)) break;
                ssize_t n=read(r->local,r->pending+r->count,sizeof r->pending-r->count);
                if(n<=0) break;
                r->count+=(size_t)n;
            }
        }
        if(r->count){
            ssize_t sent=write(r->fd,r->pending,r->count);
            if(sent>0){
                r->count-=(size_t)sent;
                if(r->count) memmove(r->pending,r->pending+sent,r->count);
            }else if(!sent || (errno!=EAGAIN && errno!=EINTR)) goto done;
        }
    }
    if(r->raw && !(++r->tick%12)){
        struct winsize size;
        if(!ioctl(r->local,TIOCGWINSZ,&size) && memcmp(&r->size,&size,sizeof size)){
            if(rt_tcp_control(r->fd,23,0,&size,sizeof size)) goto done;
            r->size=size;
            raise(SIGWINCH);
        }
    }
    struct timeval delay={0,8000};
    if(!evtimer_add(&r->timer,&delay)) return;
done:
    release(r);
}

static int prepare(Relay *r,unsigned char *tag)
{
    if(!cleanup_registered){
        if(atexit(finish_relay)) return reject(ENOMEM);
        cleanup_registered=1;
    }
    tag[16]=1;
    r->fd=relay_end(0,1,tag);
    if(r->fd<0) return -1;
    r->local=open("/dev/tty",O_RDWR|O_CLOEXEC);
    if(r->local<0 || fcntl(r->fd,F_SETFL,O_NONBLOCK) ||
       tcgetattr(r->local,&r->saved) || ioctl(r->local,TIOCGWINSZ,&r->size) ||
       rt_tcp_control(r->fd,23,0,&r->size,sizeof r->size)) return -1;
    evtimer_set(&r->timer,forward,r);
    return 0;
}

static int payload(const struct msghdr *msg)
{
    if(!msg || !msg->msg_iov || msg->msg_iovlen>IOV_MAX) return reject(EINVAL);
    size_t n=0;
    for(size_t i=0;i<msg->msg_iovlen;i++){
        const struct iovec *v=&msg->msg_iov[i];
        if(v->iov_len && !v->iov_base) return reject(EFAULT);
        if(v->iov_len>SIZE_MAX-n) return reject(EINVAL);
        n+=v->iov_len;
    }
    return n>4064?4064:(int)n;
}

static void scatter(const struct msghdr *msg,unsigned char *p,size_t n,int gather)
{
    for(size_t i=0;i<msg->msg_iovlen && n;i++){
        const struct iovec *v=&msg->msg_iov[i];
        size_t k=v->iov_len<n?v->iov_len:n;
        if(!k) continue;
        if(gather) memcpy(p,v->iov_base,k);
        else memcpy(v->iov_base,p,k);
        n-=k;
        p+=k;
    }
}

/* imsg sends precisely one duplicate of each standard stream. The
   receiving process can only open the offered byte channel, once. */
ssize_t sendmsg(int fd,const struct msghdr *msg,int flags)
{
    int n=payload(msg);
    if(n<=0) return n;
    if(flags || msg->msg_namelen) return reject(ENOTSUP);
    if(!msg->msg_controllen) return writev(fd,msg->msg_iov,(int)msg->msg_iovlen);
    struct cmsghdr *h=CMSG_FIRSTHDR(msg);
    if(!h || msg->msg_controllen!=CMSG_SPACE(sizeof(int)) || h->cmsg_len!=CMSG_LEN(sizeof(int)) ||
       h->cmsg_level!=SOL_SOCKET || h->cmsg_type!=SCM_RIGHTS) return reject(EINVAL);
    int source;
    memcpy(&source,CMSG_DATA(h),sizeof source);
    int mode=fcntl(source,F_GETFL);
    if(mode<0) return -1;
    /* Ordinary commands use the imsg channel for command output. The
       interactive server needs just the duplex terminal on stdin. */
    if((mode&O_ACCMODE)==O_WRONLY || !isatty(source) || !isatty(STDOUT_FILENO))
        return writev(fd,msg->msg_iov,(int)msg->msg_iovlen);
    Relay *r=&relay;
    if(r->fd>=0) return reject(EBUSY);
    unsigned char data[4096]={0};
    if(prepare(r,data)) goto failed;
    scatter(msg,data+32,(size_t)n,1);
    int rc=rt_tcp_control(fd,17,0,data,(size_t)n+32);
    if(rc<=0) goto failed;
    struct timeval delay={0,1000};
    if(evtimer_add(&r->timer,&delay)) goto failed;
    return rc;
failed:
    {
        int saved=errno;
        release(r);
        return reject(saved);
    }
}

ssize_t recvmsg(int fd,struct msghdr *msg,int flags)
{
    int n=payload(msg);
    if(n<=0) return n;
    if(flags) return reject(ENOTSUP);
    unsigned char data[4096];
    int rc=rt_tcp_control(fd,18,0,data,(size_t)n+32);
    if(rc<=0) return rc;
    if(rc<=32 || rc>n+32 || data[16]>1) return reject(EBADMSG);
    if(data[16]){
        if(!msg->msg_control || msg->msg_controllen<CMSG_SPACE(sizeof(int))) return reject(EMSGSIZE);
        int stream=relay_end(1,1,data);
        if(stream<0) return -1;
        struct terminal *t=&nx_terminals[stream];
        t->role=NX_REMOTE;
        t->mode=(struct termios){.c_iflag=ICRNL,.c_cflag=CS8,.c_lflag=ICANON|ECHO,
            .c_cc={1,0,0,0,4,0,127,21,3,17,19}};
        struct cmsghdr *h=CMSG_FIRSTHDR(msg);
        h->cmsg_len=CMSG_LEN(sizeof stream);
        h->cmsg_level=SOL_SOCKET;
        h->cmsg_type=SCM_RIGHTS;
        memcpy(CMSG_DATA(h),&stream,sizeof stream);
        msg->msg_controllen=CMSG_SPACE(sizeof stream);
    }else msg->msg_controllen=0;
    msg->msg_flags=0;
    msg->msg_namelen=0;
    scatter(msg,data+32,(size_t)rc-32,0);
    return rc-32;
}

static struct terminal *terminal(int fd)
{
    if(fd<0 || fd>=NX_OPEN_MAX || !nx_terminals[fd].role) return NULL;
    return &nx_terminals[fd];
}

int nx_service_close(int fd)
{
    struct terminal *t=terminal(fd);
    if(t) *t=(struct terminal){0};
    return close(fd);
}

int nx_isatty(int fd){return terminal(fd)?1:isatty(fd);}

int nx_service_get(int fd,struct termios *mode)
{
    struct terminal *t=terminal(fd);
    if(!t) return tcgetattr(fd,mode);
    if(!mode) return reject(EFAULT);
    *mode=t->mode;
    return 0;
}

int nx_service_set(int fd,int action,const struct termios *mode)
{
    struct terminal *t=terminal(fd);
    if(!t) return tcsetattr(fd,action,mode);
    if(!mode) return reject(EFAULT);
    if(action!=TCSANOW && action!=TCSADRAIN && action!=TCSAFLUSH) return reject(EINVAL);
    if(t->role==NX_REMOTE && rt_tcp_control(fd,21,!(mode->c_lflag&ICANON),NULL,0)) return -1;
    t->mode=*mode;
    return 0;
}

int nx_service_flush(int fd,int what)
{
    if(!terminal(fd)) return tcflush(fd,what);
    /* Output is sent synchronously. There is no local queue to discard. */
    return what==1?0:reject(ENOTSUP);
}

int nx_service_ioctl(int fd,unsigned long request,...)
{
    struct terminal *t=terminal(fd);
    if(request!=TIOCGWINSZ && request!=TIOCSWINSZ && request!=FIONREAD) return reject(ENOTTY);
    va_list ap;
    va_start(ap,request);
    if(request==FIONREAD){
        int *bytes=va_arg(ap,int *);
        va_end(ap);
        if(t) return reject(ENOTSUP);
        return ioctl(fd,request,bytes);
    }
    struct winsize *ws=va_arg(ap,struct winsize *);
    va_end(ap);
    if(!ws) return reject(EFAULT);
    if(!t) return ioctl(fd,request,ws);
    if(request==TIOCSWINSZ){
        if(t->role!=NX_MASTER) return reject(ENOTTY);
        if(nx_pty_resize(fd,ws)) return -1;
        t->size=*ws;
        return 0;
    }
    if(t->role==NX_REMOTE){
        if(rt_tcp_control(fd,24,0,ws,sizeof *ws)<0) return -1;
        if(!ws->ws_row || !ws->ws_col || ws->ws_row>32767 || ws->ws_col>32767)
            return reject(EIO);
    }else *ws=t->size;
    return 0;
}
