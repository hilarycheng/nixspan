#include "internal.h"
#include <sys/ioctl.h>
#include <stdarg.h>
#include <termios.h>
API NtReleaseMutant(HANDLE,PLONG);
API NtSetEvent(HANDLE,PLONG);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);

static volatile TtyMessage *message;
static TtyPort port;
/* Without a tty, a standalone Native invocation owns a logical group.
   Its fork children inherit the group. There is no global PID registry. */
static pid_t detached_group;

const TtyPort *rt_tty_port(void){return &port;}

void rt_tty_inherit(const TtyPort *p,BOOLEAN enable)
{
    /* Do not continue with a partially inheritable channel. */
    if(rt_inherit(p->section,enable) || rt_inherit(p->request,enable) ||
       rt_inherit(p->reply,enable) || rt_inherit(p->guard,enable) ||
       rt_inherit(p->groups,enable)) _exit(118);
}

/* Each tty-run creates a new session. The group lock is independent from
   blocking console IO. Never open a process by a PID from shared memory. */
static int groups_lock(void)
{
    if(!message) return fail(ENOSYS);
    NTSTATUS status=NtWaitForSingleObject(port.groups,FALSE,NULL);
    if(status==0x80) message->groups_failed=1;
    else if(status) return fail(EIO);
    if(!message->groups_failed) return 0;
    if(NtReleaseMutant(port.groups,NULL)<0) _exit(118);
    return fail(EIO);
}

static int groups_done(int value)
{
    if(NtReleaseMutant(port.groups,NULL)<0) _exit(118);
    return value;
}

static volatile TtyMember *member(pid_t pid)
{
    for(int i=0;i<TTY_MEMBERS;i++)
        if(message->members[i].pid==pid) return &message->members[i];
    return NULL;
}

static int group_exists(pid_t group)
{
    for(int i=0;i<TTY_MEMBERS;i++)
        if(message->members[i].pid>0 && message->members[i].group==group) return 1;
    return 0;
}

static int register_member(pid_t parent,pid_t id,int exec)
{
    if(groups_lock()) return -1;
    if(id<=0 || parent<=0) return groups_done(fail(EINVAL));
    /* The parent and child can reach this point in either order on fork. */
    if(member(id)) return groups_done(exec?fail(EACCES):0);
    volatile TtyMember *slot=member(0);
    if(!slot) return groups_done(fail(EAGAIN));
    pid_t group=id;
    if(!message->leader && exec){
        message->leader=id;
        message->foreground=id;
    }else{
        volatile TtyMember *from=member(parent);
        if(!from || (group=from->group)<=0) return groups_done(fail(ESRCH));
        if(exec) from->executed=1;
    }
    slot->executed=0;
    slot->group=group;
    slot->pid=id;
    return groups_done(0);
}

void rt_tty_fork(pid_t parent,pid_t child)
{
    if(!message){
        if(!detached_group) detached_group=parent;
        return;
    }
    if(register_member(parent,child,0)) _exit(118);
}

void rt_tty_reap(pid_t child)
{
    if(!message || groups_lock()) return;
    volatile TtyMember *slot=member(child);
    if(slot) slot->pid=0;
    groups_done(0);
}

pid_t getpgid(pid_t pid)
{
    if(pid<0) return fail(EINVAL);
    if(!message){
        if(pid && pid!=getpid() && !rt_fork_child(pid)) return fail(ENOSYS);
        return detached_group?detached_group:getpid();
    }
    if(groups_lock()) return -1;
    volatile TtyMember *slot=member(pid?pid:getpid());
    pid_t group=slot?slot->group:0;
    return groups_done(group>0?group:fail(ESRCH));
}

pid_t getpgrp(void){return getpgid(0);}

int setpgid(pid_t pid,pid_t group)
{
    if(pid<0 || group<0) return fail(EINVAL);
    pid_t self=getpid();
    if(!pid) pid=self;
    if(!group) group=pid;
    if(pid!=self && rt_stop_child(pid,0)) return fail(ESRCH);
    if(groups_lock()) return -1;
    volatile TtyMember *slot=member(pid);
    if(!slot) return groups_done(fail(ESRCH));
    if(slot->executed) return groups_done(fail(EACCES));
    if(pid==message->leader || (group!=pid && !group_exists(group)))
        return groups_done(fail(EPERM));
    slot->group=group;
    return groups_done(0);
}

pid_t tcgetpgrp(int fd)
{
    if(!isatty(fd) || groups_lock()) return -1;
    pid_t group=message->foreground;
    return groups_done(group>0?group:fail(EIO));
}

int tcsetpgrp(int fd,pid_t group)
{
    if(!isatty(fd)) return -1;
    if(group<=0) return fail(EINVAL);
    if(groups_lock()) return -1;
    volatile TtyMember *self=member(getpid());
    /* Only the controller can take the terminal back from the background.
       Until job-control signals exist, reject other background changes. */
    if(!self || !group_exists(group) ||
       (self->pid!=message->leader && self->group!=message->foreground))
        return groups_done(fail(EPERM));
    message->foreground=group;
    return groups_done(0);
}

static int foreground(void)
{
    if(groups_lock()) return -1;
    volatile TtyMember *self=member(getpid());
    return groups_done(self && self->group==message->foreground?0:fail(EIO));
}

static int finish(int result)
{
    if(NtReleaseMutant(port.guard,NULL)<0) _exit(118);
    return result;
}

static int acquire_with_timeout(PLARGE_INTEGER timeout)
{
    NTSTATUS status=NtWaitForSingleObject(port.guard,FALSE,timeout);
    if(status==0x102) return fail(EAGAIN);
    /* An abandoned transaction may still have a pending reply. */
    if(status==0x80) message->failed=1;
    else if(status!=0) return fail(EIO);
    if(message->failed) return finish(fail(EIO));
    return 0;
}

static int acquire(void){return acquire_with_timeout(NULL);}

static int transact(ULONG op,ULONG count)
{
    message->op=op;
    message->count=count;
    message->result=-1;
    if(NtSetEvent(port.request,NULL)<0 || NtWaitForSingleObject(port.reply,FALSE,NULL)!=0){
        message->failed=1;
        return fail(EIO);
    }
    LONG n=message->result;
    if(n==TTY_INTERRUPTED && op==TTY_READ) return fail(EINTR);
    if(n<0 || (ULONG)n>count) return fail(EIO);
    return (int)n;
}

int rt_tty_readable(void)
{
    if(!message) return fail(ENOSYS);
    LARGE_INTEGER zero={0};
    if(acquire_with_timeout(&zero)) return -1;
    if(foreground()) return finish(-1);
    ULONG pos=message->pos,len=message->len;
    if(pos>len || len>TTY_CAP) return finish(fail(EIO));
    if(pos<len) return finish(1);
    if(!message->raw) return finish(fail(ENOSYS));
    return finish(transact(TTY_POLL,1));
}

/* Transparent byte streams for host-owned handles. The wire count bounds
   both the caller's buffer and shared memory, even for a corrupt reply. */
int rt_stream_readable(void)
{
    LARGE_INTEGER zero={0};
    if(acquire_with_timeout(&zero)) return -1;
    return finish(transact(TTY_STREAM_POLL,1));
}

ssize_t rt_stream_read(void *buf,size_t count)
{
    if(acquire()) return -1;
    int n=transact(TTY_STREAM_READ,(ULONG)min(count,TTY_CAP));
    for(int i=0;i<n;i++) ((char *)buf)[i]=message->bytes[i];
    return finish(n);
}

ssize_t rt_stream_write(int fd,const void *buf,size_t count)
{
    ULONG n=(ULONG)min(count,TTY_CAP);
    if(acquire()) return -1;
    for(ULONG i=0;i<n;i++) message->bytes[i]=((const char *)buf)[i];
    return finish(transact(fd==1?TTY_STREAM_OUT:TTY_STREAM_ERR,n));
}

static ssize_t tty_read(void *buf,size_t count)
{
    if(acquire()) return -1;
    if(foreground()) return finish(-1);
    /* Keep unread bytes on the shared terminal, not in the forked address spaces.
       Check local snapshots before indexing any shared data. */
    ULONG pos=message->pos,len=message->len;
    if(pos>len || len>TTY_CAP) return finish(fail(EIO));
    if(pos==len){
        int n=transact(TTY_READ,TTY_CAP);
        if(n<=0) return finish(n);
        pos=0;
        message->len=len=(ULONG)n;
        for(ULONG i=0;i<len;i++) message->pending[i]=message->bytes[i];
    }
    ULONG take=(ULONG)min(count,len-pos);
    for(ULONG i=0;i<take;i++) ((char *)buf)[i]=message->pending[pos++];
    message->pos=pos;
    return finish((int)take);
}

static ssize_t tty_write(int fd,const void *buf,size_t count)
{
    ULONG n=(ULONG)min(count,TTY_CAP);
    const unsigned char *s=buf;
    /* Never split a UTF-8 sequence at the shared buffer boundary. */
    if(n<count) while(n && (s[n]&0xc0)==0x80) --n;
    if(!n) return fail(EIO);
    if(acquire()) return -1;
    for(ULONG i=0;i<n;i++) message->bytes[i]=(char)s[i];
    return finish(transact(fd==1?TTY_OUT:TTY_ERR,n));
}

static int take_handle(HANDLE h,BOOLEAN inherit)
{
    struct { BOOLEAN inherit,protect; } attr;
    return (LONG_PTR)h>0 && !((ULONG_PTR)h&3) &&
           NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)>=0 &&
           attr.inherit==inherit && !attr.protect && (!inherit || !rt_inherit(h,FALSE));
}

static int import_tty(const TtyPort *p,BOOLEAN inherit)
{
    port=*p;
    if(port.magic!=TTY_MAGIC || port.parent!=(ULONG)getppid() ||
       !take_handle(port.section,inherit) || !take_handle(port.request,inherit) ||
       !take_handle(port.reply,inherit) || !take_handle(port.guard,inherit) ||
       !take_handle(port.groups,inherit) || rt_clean_handles()) return -1;
    PVOID view=NULL;
    SIZE_T size=sizeof(TtyMessage);
    if(NtMapViewOfSection(port.section,(HANDLE)(LONG_PTR)-1,&view,0,0,NULL,&size,
        1,0,PAGE_READWRITE)<0 || size<sizeof(TtyMessage)) return -1;
    /* ViewShare for fork. Retain the section handle for a subsequent exec. */
    message=view;
    if(register_member(getppid(),getpid(),1)) return -1;
    rt_set_io(tty_read,tty_write);
    return 0;
}

int rt_import_tty(const TtyPort *p){return import_tty(p,TRUE);}
int rt_receive_tty(const TtyPort *p){return import_tty(p,FALSE);}

/* Raw reads deliver at most one Unicode scalar at a time. Report the bytes
   available to the next read. A split scalar lives in the session queue,
   independent of the address space that read its first byte. */
static int available_bytes(int *out)
{
    if(!out) return fail(EFAULT);
    LARGE_INTEGER zero={0};
    if(acquire_with_timeout(&zero)) return -1;
    if(foreground()) return finish(-1);
    if(!message->raw) return finish(fail(ENOTSUP));
    ULONG pos=message->pos,len=message->len;
    if(pos>len || len>TTY_CAP) return finish(fail(EIO));
    int n=pos<len?(int)(len-pos):transact(TTY_POLL,4);
    if(n<0) return finish(-1);
    *out=n;
    return finish(0);
}

int ioctl(int fd,unsigned long request,...)
{
    if(!isatty(fd)) return -1;
    if(request!=TIOCGWINSZ && request!=FIONREAD) return fail(ENOTTY);
    va_list args;
    va_start(args,request);
    if(request==FIONREAD){
        int *out=va_arg(args,int *);
        va_end(args);
        return available_bytes(out);
    }
    struct winsize *out=va_arg(args,struct winsize *);
    va_end(args);
    if(!out) return fail(EFAULT);
    if(acquire()) return -1;
    if(transact(TTY_SIZE,0)) return finish(-1);
    ULONG rows=message->rows,cols=message->cols;
    finish(0);
    if(!rows || !cols || rows>32767 || cols>32767) return fail(EIO);
    *out=(struct winsize){(unsigned short)rows,(unsigned short)cols,0,0};
    return 0;
}

int tcgetattr(int fd,struct termios *out)
{
    if(!isatty(fd)) return -1;
    if(!out) return fail(EFAULT);
    if(acquire()) return -1;
    if(transact(TTY_GET,0)) return finish(-1);
    ULONG raw=message->raw;
    finish(0);
    if(raw>1) return fail(EIO);
    *out=(struct termios){raw?0:ICRNL,0,0,raw?0:ICANON|ECHO,{1,0,0,0}};
    return 0;
}

int tcsetattr(int fd,int action,const struct termios *in)
{
    if(!isatty(fd)) return -1;
    if(!in) return fail(EFAULT);
    /* Console output is synchronous. There is no output queue to drain. */
    if((action!=TCSANOW && action!=TCSADRAIN) || in->c_oflag || in->c_cflag ||
       in->c_cc[VMIN]!=1 || in->c_cc[VTIME] || in->c_cc[VSUSP] || in->c_cc[VQUIT])
        return fail(EINVAL);
    int raw=!in->c_lflag && !in->c_iflag;
    if(!raw && (in->c_lflag!=(ICANON|ECHO) || in->c_iflag!=ICRNL)) return fail(EINVAL);
    if(acquire()) return -1;
    if(foreground()) return finish(-1);
    return finish(transact(raw?TTY_RAW:TTY_LINE,0));
}
