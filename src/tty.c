#include "internal.h"
#include <sys/ioctl.h>
#include <fcntl.h>
#include <stdarg.h>
#include <termios.h>
#include <string.h>
API NtReleaseMutant(HANDLE,PLONG);
API NtSetEvent(HANDLE,PLONG);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);

static volatile TtyMessage *message;
#ifdef NX_LIFE_TRACE
#include "lifecycle/child.h"
long long life_ticks[10];
void life_git_ready(void){life_ticks[4]=life_counter();}
#ifdef NX_PROMPT_TIMING
static long long builtin_start,builtin_end;
void life_builtin_start(void){builtin_start=life_counter();}
void life_builtin_end(void){if(!builtin_end) builtin_end=life_counter();}
#endif
void life_finish(void)
{
    if(!message) return;
#ifdef NX_PROMPT_TIMING
    message->builtin_start=builtin_start;
    message->builtin_end=builtin_end;
#else
    if(!life_ticks[4]) life_ticks[4]=life_ticks[3];
#endif
    for(int i=0;i<10;i++) message->life[i]=life_ticks[i];
    message->life[5]=life_counter();
}
#endif
static TtyPort port;
static unsigned terminal_id;
static int separated;
int rt_separate_session(void){return separated;}

/* /dev/tty is the generic controlling-terminal alias. A concrete terminal
   name is only meaningful on its own live channel. Never open a PID. */
static void terminal_name(char path[24])
{
    memcpy(path,"/dev/pts/",9);
    unsigned id=terminal_id;
    size_t end=9;
    do{path[end++]=(char)('0'+id%10);id/=10;}while(id);
    path[end]=0;
    for(size_t i=9,j=end-1;i<j;i++,j--){
        char c=path[i];path[i]=path[j];path[j]=c;
    }
}

int rt_own_terminal(const char *name)
{
    if(!message || !terminal_id) return 0;
    char path[24];
    terminal_name(path);
    return !strcmp(name,path);
}

char *ttyname(int fd)
{
    static char path[24];
    if(!isatty(fd)) return NULL;
    if(!message || !terminal_id){errno=ENOTTY;return NULL;}
    terminal_name(path);
    return path;
}
/* Without a tty, a standalone Native invocation owns a logical group.
   Its fork children inherit the group. There is no global PID registry. */
static pid_t detached_group;
/* Private record of the controller's last successful tcsetpgrp. Never
   select an interrupt target solely from writable shared memory. */
static pid_t confirmed_foreground;
/* Local evidence for a nested interactive shell. A foreground exec can
   form its own group, then take the tty back from a job it launched. */
static pid_t exec_foreground,delegated_foreground;
int rt_nested_controller;
HANDLE rt_interrupt_event;
HANDLE rt_read_ready;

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

static pid_t session_of(volatile TtyMember *slot)
{
    int sid=message->sessions[slot-message->members];
    return sid?sid:message->leader;
}

static int group_exists(pid_t group,pid_t sid)
{
    for(int i=0;i<TTY_MEMBERS;i++)
        if(message->members[i].pid>0 && message->members[i].group==group &&
           session_of(&message->members[i])==sid) return 1;
    return 0;
}

/* Used only by the controller while holding the group lock. */
pid_t rt_stage_group(pid_t child)
{
    volatile TtyMember *slot=member(child);
    return slot?slot->group:0;
}

static int register_member(pid_t parent,pid_t id,int exec)
{
    if(groups_lock()) return -1;
    if(id<=0 || parent<=0) return groups_done(fail(EINVAL));
    /* The parent and child can reach this point in either order on fork. */
    if(member(id)) return groups_done(exec?fail(EACCES):0);
    volatile TtyMember *slot=member(0);
    if(!slot) return groups_done(fail(EAGAIN));
    pid_t group=id,sid=id;
    if(!message->leader && exec){
        message->leader=id;
        message->foreground=id;
    }else{
        volatile TtyMember *from=member(parent);
        if(!from || (group=from->group)<=0) return groups_done(fail(ESRCH));
        sid=session_of(from);
        if(exec) from->executed=1;
    }
    message->sessions[slot-message->members]=sid;
    if(id==getpid()) separated=sid!=message->leader;
    slot->executed=0;
    slot->group=group;
    slot->pid=id;
    if(exec && id==getpid() && group==message->foreground) exec_foreground=group;
    return groups_done(0);
}

void rt_tty_fork(pid_t parent,pid_t child)
{
    if(!message){
        if(!detached_group) detached_group=parent;
        return;
    }
    /* The parent may have registered the child before it returns from fork. */
    if((exec_foreground || delegated_foreground) && child==getpid())
        exec_foreground=delegated_foreground=0;
    if(register_member(parent,child,0)) _exit(118);
}

void rt_tty_reap(pid_t child)
{
    if(!message || groups_lock()) return;
    volatile TtyMember *slot=member(child);
    if(slot && slot->group==child && message->foreground==child && rt_fork_child(child))
        delegated_foreground=child;
    if(slot) slot->pid=0;
    groups_done(0);
}

API NtUnmapViewOfSection(HANDLE,PVOID);
void rt_tty_detach(void)
{
    pid_t self=getpid();
    rt_drop_terminal();
    if(message){
        rt_tty_reap(self);
        if(NtUnmapViewOfSection((HANDLE)(LONG_PTR)-1,(PVOID)message) ||
           NtClose(port.section) || NtClose(port.request) || NtClose(port.reply) ||
           NtClose(port.guard) || NtClose(port.groups)) _exit(118);
        message=NULL;
        port=(TtyPort){0};
    }
    if(rt_read_ready && NtClose(rt_read_ready)) _exit(118);
    rt_read_ready=NULL;
    confirmed_foreground=exec_foreground=delegated_foreground=0;
    rt_nested_controller=0;
    detached_group=self;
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

pid_t getsid(pid_t pid)
{
    if(pid<0) return fail(EINVAL);
    if(!message) return getpgid(pid);
    if(groups_lock()) return -1;
    volatile TtyMember *slot=member(pid?pid:getpid());
    return groups_done(slot?session_of(slot):fail(ESRCH));
}

/* Start a POSIX session without releasing the worker lease or Windows job.
   Existing descriptors remain open, but there is no controlling terminal. */
pid_t setsid(void)
{
    pid_t self=getpid();
    if(!message){
        if(getpgrp()==self) return fail(EPERM);
        detached_group=self;
    }else{
        if(groups_lock()) return -1;
        volatile TtyMember *slot=member(self);
        if(!slot || slot->group==self || group_exists(self,session_of(slot)))
            return groups_done(fail(EPERM));
        message->sessions[slot-message->members]=self;
        slot->group=self;
        groups_done(0);
    }
    confirmed_foreground=exec_foreground=delegated_foreground=0;
    rt_nested_controller=0;
    separated=1;
    return self;
}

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
    volatile TtyMember *caller=member(self);
    if(!caller || session_of(slot)!=session_of(caller) || session_of(slot)==pid)
        return groups_done(fail(EPERM));
    if(slot->executed){
        /* The child may already have joined the group and exec'd before
           the parent's matching setpgid. Keep the POSIX EACCES result. */
        if(pid!=self && slot->group==group) rt_job_set_group(pid,group);
        return groups_done(fail(EACCES));
    }
    if(pid==message->leader || (group!=pid && !group_exists(group,session_of(slot))))
        return groups_done(fail(EPERM));
    slot->group=group;
    if(pid!=self) rt_job_set_group(pid,group);
    else if(group!=pid && group==message->foreground){
        int saved=errno;
        (void)rt_job_claim();
        errno=saved;
    }
    return groups_done(0);
}

pid_t rt_job_tcgetpgrp(int fd,int blocked)
{
    if(separated) return fail(ENOTTY);
    if(!isatty(fd) || groups_lock()) return -1;
    pid_t group=message->foreground;
    /* A shell launched in its own foreground group may skip tcsetpgrp.
       Recognize its job-control probe before the first startup pipeline.
       Require the private foreground exec record and leave the tty alone. */
    if(blocked && !rt_interrupt_event && group==exec_foreground &&
       group==getpid() && group!=message->leader && rt_stage_group(group)==group)
        rt_nested_controller=1;
    return groups_done(group>0?group:fail(EIO));
}

pid_t tcgetpgrp(int fd){return rt_job_tcgetpgrp(fd,0);}

int rt_job_tcsetpgrp(int fd,pid_t group,int blocked)
{
    if(separated) return fail(ENOTTY);
    if(!isatty(fd)) return -1;
    if(group<=0) return fail(EINVAL);
    if(groups_lock()) return -1;
    volatile TtyMember *self=member(getpid());
    if(!self || !group_exists(group,message->leader)) return groups_done(fail(EPERM));
    /* A direct job-aware child with SIGTTOU blocked or ignored can claim
       only its own group, and never displace a different foreground job. */
    if(self->pid!=message->leader){
        pid_t current=message->foreground;
        if(blocked && !rt_interrupt_event && exec_foreground==current &&
           group==self->pid && group==self->group)
            rt_nested_controller=1;
        if(group==current && self->group==current) return groups_done(0);
        if(blocked && current>0 && group==self->pid && group==self->group &&
           (current==exec_foreground || current==delegated_foreground || rt_fork_child(current))){
            exec_foreground=delegated_foreground=0;
        }else if(blocked && self->group==group && group!=message->leader &&
           current==getppid() && (current==message->leader || group==self->pid)){
            if(rt_job_claim()) return groups_done(-1);
        }else if(self->group!=current) return groups_done(fail(EPERM));
        if(self->group==current && group!=current){
            delegated_foreground=rt_fork_child(group)?group:0;
            exec_foreground=0;
        }
    }
    if(group!=message->foreground) InterlockedExchange(&message->nested_interrupt,0);
    message->foreground=group;
    if(rt_interrupt_event || rt_nested_controller){
        confirmed_foreground=group;
        if(group==getpid()) rt_job_reclaim();
    }
    return groups_done(0);
}

int tcsetpgrp(int fd,pid_t group){return rt_job_tcsetpgrp(fd,group,0);}

static int foreground(void)
{
    if(separated) return fail(EIO);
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

/* Match the usual guard -> groups lock order. A terminating stage must
   never abandon a tty transaction or poison the group registry. */
int rt_tty_interrupt(void)
{
    if(!message || (!rt_interrupt_event && !rt_nested_controller)) return fail(ENOTTY);
    if(rt_nested_controller && !message->nested_interrupt) return 0;
    if(acquire()) return -1;
    if(groups_lock()) return finish(-1);
    pid_t group=rt_nested_controller?message->nested_interrupt:
        InterlockedExchange(&message->interrupt_group,0);
    int result=0;
    if(group>0 && group==message->foreground &&
       (message->leader==getpid() || rt_nested_controller) && group!=getpid()){
        result=rt_interrupt_jobs(group,confirmed_foreground==group);
        if(result>0){
            if(rt_nested_controller) delegated_foreground=group;
            InterlockedCompareExchange(&message->nested_interrupt,0,group);
            /* Exec wrappers cannot reap their own entries after termination. */
            for(int i=0;i<TTY_MEMBERS;i++)
                if(message->members[i].group==group && message->members[i].pid!=message->leader)
                    message->members[i].pid=0;
            message->pos=message->len=0;
        }
    }
    return finish(groups_done(result));
}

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
    if(n==TTY_PENDING && op==TTY_READ && rt_read_ready) return TTY_PENDING;
    if(n==TTY_BUSY && op==TTY_READ) return fail(EBUSY);
    if(n==TTY_INTERRUPTED && (op==TTY_READ || op==TTY_COLLECT)) return fail(EINTR);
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
        if(n==TTY_PENDING){
            /* A cooked read may take minutes. Free the shared transaction
               for pipeline output, including writes by another process. */
            finish(0);
            if(NtWaitForSingleObject(rt_read_ready,FALSE,NULL)!=0) return fail(EIO);
            if(acquire()) return -1;
            if(foreground()) return finish(-1);
            n=transact(TTY_COLLECT,TTY_CAP);
        }
        if(n<0 && errno==EINTR && !rt_read_ready && message->nested_interrupt){
            /* The interpreter needs the guard to cancel its foreground
               stages. Hand it back before any retry or diagnostic write.
               An unrelated console cancellation still returns EINTR. */
            finish(0);
            LARGE_INTEGER grace={.QuadPart=-2500000};
            NtWaitForSingleObject((HANDLE)(LONG_PTR)-1,FALSE,&grace);
            return fail(EINTR);
        }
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

/* A pager reads commands from the controlling terminal while stdin can
   carry the document. Keep the same foreground check as a normal tty read. */
ssize_t rt_read_tty(int fd,void *buf,size_t count)
{
    if(!isatty(fd)) return fail(ENOTTY);
    if(!count) return 0;
    if(!buf) return fail(EFAULT);
    return tty_read(buf,count);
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

API NtQueryEvent(HANDLE,ULONG,PVOID,ULONG,PULONG);
static int take_event(HANDLE h,BOOLEAN inherit,int idle)
{
    struct {ULONG type; LONG state;} info;
    ULONG got;
    if(!take_handle(h,inherit) ||
       NtQueryEvent(h,0,&info,sizeof info,&got)<0 || got!=sizeof info ||
       info.type!=1 || (idle && info.state)) return -1;
    return 0;
}

int rt_use_interrupt(HANDLE h)
{
    if(rt_interrupt_event || take_event(h,FALSE,1)) return -1;
    rt_interrupt_event=h;
    return 0;
}

int rt_use_reader(HANDLE h,BOOLEAN inherit)
{
    if(rt_read_ready || take_event(h,inherit,!inherit)) return -1;
    rt_read_ready=h;
    return 0;
}

static int import_tty(const TtyPort *p,BOOLEAN inherit)
{
    port=*p;
    if(rt_read_ready && (rt_read_ready==port.request || rt_read_ready==port.reply)) return -1;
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
    terminal_id=(unsigned)message->leader;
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
    if(request==FIOCLEX) return fcntl(fd,F_SETFD,FD_CLOEXEC);
    if(request==FIONBIO){
        va_list args;
        va_start(args,request);
        const int *enabled=va_arg(args,const int *);
        va_end(args);
        if(!enabled) return fail(EFAULT);
        return fcntl(fd,F_SETFL,*enabled?O_NONBLOCK:0);
    }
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
    if(raw>2) return fail(EIO);
    *out=(struct termios){raw==1?0:ICRNL,0,0,raw==1?0:raw==2?ICANON:ICANON|ECHO,{1,0,0,0}};
    return 0;
}

int rt_tty_flush(int fd)
{
    if(!isatty(fd) || acquire()) return -1;
    if(foreground() || transact(TTY_FLUSH,0)) return finish(-1);
    message->pos=message->len=0;
    return finish(0);
}

int rt_set_console(int fd,int action,const struct termios *in,int temporary)
{
    if(!isatty(fd)) return -1;
    if(!in) return fail(EFAULT);
    /* Console output is synchronous. There is no output queue to drain. */
    if((action!=TCSANOW && action!=TCSADRAIN) || in->c_oflag || in->c_cflag ||
       in->c_cc[VMIN]!=1 || in->c_cc[VTIME] || in->c_cc[VSUSP] || in->c_cc[VQUIT])
        return fail(EINVAL);
    int raw=!in->c_lflag && !in->c_iflag;
    if(!raw && ((in->c_lflag&~ECHO)!=ICANON || in->c_iflag!=ICRNL)) return fail(EINVAL);
    if(acquire()) return -1;
    if(foreground()) return finish(-1);
    return finish(transact(raw?(temporary?TTY_TEMP_RAW:TTY_RAW):(in->c_lflag&ECHO)?TTY_LINE:TTY_NOECHO,0));
}

int tcsetattr(int fd,int action,const struct termios *in)
{
    return rt_set_console(fd,action,in,0);
}
