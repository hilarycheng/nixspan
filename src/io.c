#include "internal.h"
#include "core/notice.h"
#include "core/tool.h"
NxEndpoint rt_endpoint;
void rt_set_parent(ULONG,ULONG);
API NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);
API NtOpenSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
API NtUnmapViewOfSection(HANDLE,PVOID);
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/pipe.h>
#include <poll.h>
#include <sys/random.h>
API NtCreateNamedPipeFile(PHANDLE,ULONG,POBJECT_ATTRIBUTES,PIO_STATUS_BLOCK,ULONG,ULONG,
                          ULONG,ULONG,ULONG,ULONG,ULONG,ULONG,ULONG,PLARGE_INTEGER);
API NtSetInformationObject(HANDLE,ULONG,PVOID,ULONG);
API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
NsMounts rt_mounts;
HANDLE rt_anchors[NS_ANCHORS];

static int validate_mounts(void)
{
    if(rt_mounts.count>NS_MOUNTS) return -1;
    for(ULONG i=0;i<rt_mounts.count;i++){
        const NsMount *m=&rt_mounts.entry[i];
        if(m->key[0]!='/' || m->key[NS_POINT-1] || m->base[NS_BASE-1] ||
           m->base[0]<'A' || m->base[0]>'Z' || m->base[1]!=':' || m->base[2]!='\\' || !m->base[3]) return -1;
        for(size_t j=3;m->base[j];j++)
            if(m->base[j]==':' || m->base[j]=='/' ||
               (m->base[j]=='\\' && (!m->base[j+1] || m->base[j+1]=='\\')) ||
               ((m->base[j]=='.' || m->base[j]==' ') && (!m->base[j+1] || m->base[j+1]=='\\'))) return -1;
    }
    return 0;
}
const UNICODE_STRING *rt_shell_image;

/* An image section can retain its old name after a package moves. A clone
   may report that stale name even when the newly launched shell does not.
   Snapshot only the original process's kernel path, before its first fork.
   The spawn protocol never accepts a path from a ticket or the environment. */
static int remember_shell(void)
{
    static struct { UNICODE_STRING value; WCHAR buf[RT_PATH_UNITS]; } self;
    if(rt_shell_image || NtQueryInformationProcess((HANDLE)(LONG_PTR)-1,(PROCESSINFOCLASS)43,
       &self,sizeof self,NULL)<0 || self.value.Buffer!=self.buf ||
       self.value.Length>sizeof self.buf || self.value.Length%2 || self.value.Length<8)
        return -1;
    for(size_t i=0;i<self.value.Length/2;i++) if(!self.buf[i]) return -1;
    rt_shell_image=&self.value;
    return 0;
}

/* Only pool-backed command runners opt into installed /bin lookup. */
int rt_tool_lookup(void)
{
    return rt_endpoint.server && (rt_shell_image || !remember_shell())?0:fail(EACCES);
}

#include <sys/resource.h>
API NtQueryInformationJobObject(HANDLE,JOBOBJECTINFOCLASS,PVOID,ULONG,PULONG);
enum { FDS=RT_FDS };
int getrlimit(int resource,struct rlimit *limit)
{
    if(!limit) return fail(EFAULT);
    rlim_t value;
    switch(resource){
    case RLIMIT_NOFILE:
        value=FDS;
        break;
    case RLIMIT_FSIZE:
        /* No per-process file-size limit. Filesystem limits still apply. */
        value=RLIM_INFINITY;
        break;
    case RLIMIT_NPROC:{
        /* Query only the caller's current job. This is its configured
           process ceiling, not a count of free slots or a machine quota. */
        JOBOBJECT_BASIC_LIMIT_INFORMATION job;
        NTSTATUS status=NtQueryInformationJobObject(NULL,JobObjectBasicLimitInformation,
                                                    &job,sizeof job,NULL);
        if(status<0) return fail((ULONG)status==0xc0000022?EACCES:ENOTSUP);
        value=(job.LimitFlags&JOB_OBJECT_LIMIT_ACTIVE_PROCESS)?job.ActiveProcessLimit:RLIM_INFINITY;
        break;
    }
    default:
        return fail(ENOTSUP);
    }
    *limit=(struct rlimit){value,value};
    return 0;
}
static HANDLE files[FDS];
enum { RT_REGULAR=1, RT_NULL=2, RT_TCP4=3, RT_TCP6=4, RT_RANDOM=5, RT_LOCAL=6, RT_UDP4=7, RT_UDP6=8, RT_FIFO=9 };
static int object_kind[FDS];
typedef struct { SRWLOCK lock; LONGLONG timeout[2]; int refs; } Channel;
static Channel channel_pool[FDS],*channels[FDS];
int rt_datagram(int fd)
{
    return fd>=0 && fd<FDS && (object_kind[fd]==RT_UDP4 || object_kind[fd]==RT_UDP6);
}
static int access_flags[FDS]={O_RDONLY,O_WRONLY,O_WRONLY};
static int descriptor_flags[FDS];
/* Share conversions across dup aliases, never across unrelated opens.
   Kernel byte locks belong to a process and its open file object. */
static struct { unsigned long long group; pid_t owner; int type; } advisory[FDS];
static unsigned long long next_group;
/* Keep the actual kernel ranges so a single unlock can cover multiple
   grants. Windows requires each unlock to match one previous lock.
   Aliases of an open file share a group. A fork inherits no record locks. */
enum { MAX_RECORDS=128 };
typedef struct { unsigned long long group; off_t start,end; int type; } Record;
static Record records[MAX_RECORDS];
static pid_t record_owner;

static void forget_records(int fd)
{
    unsigned long long group=advisory[fd].group;
    if(!group || !record_owner) return;
    for(int i=0;i<FDS;i++)
        if(i!=fd && advisory[i].group==group) return;
    for(int i=0;i<MAX_RECORDS;i++)
        if(records[i].group==group) records[i].group=0;
}

/* 1..3 are console ports. 4..6 are non-tty byte streams on the same
   private request channel. Preserve their original endpoint across dup2. */
enum { STREAM_IN=4, STREAM_OUT, STREAM_ERR, /* next tag reserved for /dev/null */
       TTY_RDWR_OUT=8, TTY_RDWR_ERR };
static int duplex_tty(int port){return port==TTY_RDWR_OUT || port==TTY_RDWR_ERR;}
static int tty_input(int port){return port==NS_INPUT || duplex_tty(port);}
static int tty_output(int port)
{
    if(port==TTY_RDWR_OUT) return NS_OUTPUT;
    if(port==TTY_RDWR_ERR) return NS_ERROR;
    return port==NS_OUTPUT || port==NS_ERROR?port:0;
}
static int terminal[FDS]={1,2,3};
API NtDuplicateObject(HANDLE,HANDLE,HANDLE,PHANDLE,ACCESS_MASK,ULONG,ULONG);
#define SELF ((HANDLE)(LONG_PTR)-1)
#include "core/fifo.h"
static rt_input_fn input;
static rt_output_fn output;
static int has_tty;
static int git_tool,git_input=-1;
static ClientKey clients;

/* Wake local pollers when another thread writes a notification or closes
   a pipe. Snapshot before probing so a change cannot race the sleep.
   Cross-process events still need the bounded timeout. */
API RtlWaitOnAddress(volatile VOID *,PVOID,SIZE_T,PLARGE_INTEGER);
NTSYSAPI VOID NTAPI RtlWakeAddressAll(PVOID);
API NtCreateEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,ULONG,BOOLEAN);
API NtSetEvent(HANDLE,PLONG);
API NtWaitForMultipleObjects(ULONG,HANDLE *,ULONG,BOOLEAN,PLARGE_INTEGER);
static LONG pipe_generation,pipe_waiters,console_waiters;
static HANDLE poll_event;
void rt_after_fork_io(void)
{
    poll_event=NULL;
    pipe_waiters=console_waiters=0;
    /* Git replaces stdin with its helper protocol pipe after fork. Keep
       an existing interactive reader private until the helper exec. */
    if(git_tool && git_input<0 && has_tty && terminal[0]==NS_INPUT &&
       terminal[2]==NS_ERROR && !(descriptor_flags[0]&FD_CLOEXEC) && !rt_separate_session()){
        int saved=errno;
        git_input=fcntl(0,F_DUPFD_CLOEXEC,FDS-1);
        errno=saved;
    }
}
static void pipe_changed(void)
{
    InterlockedIncrement(&pipe_generation);
    if(InterlockedCompareExchange(&pipe_waiters,0,0)) RtlWakeAddressAll(&pipe_generation);
    if(InterlockedCompareExchange(&console_waiters,0,0)) NtSetEvent(poll_event,NULL);
}
static int poll_delay(LONG observed,LARGE_INTEGER interval,int console)
{
    if(console && rt_read_ready){
        /* A raw key arrives in the broker process. A local pipe write can
           also unblock the reader. Wait for either without a timer tick. */
        HANDLE event=InterlockedCompareExchangePointer(&poll_event,NULL,NULL);
        if(!event){
            if(NtCreateEvent(&event,EVENT_MODIFY_STATE|SYNCHRONIZE,NULL,1,FALSE)<0) return fail(EIO);
            HANDLE other=InterlockedCompareExchangePointer(&poll_event,event,NULL);
            if(other){NtClose(event);event=other;}
        }
        HANDLE events[2]={rt_read_ready,event};
        InterlockedIncrement(&console_waiters);
        NTSTATUS result=InterlockedCompareExchange(&pipe_generation,0,0)!=observed?0:
                        NtWaitForMultipleObjects(2,events,1,FALSE,&interval);
        InterlockedDecrement(&console_waiters);
        return result==0 || result==1 || result==0x102?0:fail(EIO);
    }
    InterlockedIncrement(&pipe_waiters);
    NTSTATUS status=RtlWaitOnAddress(&pipe_generation,&observed,sizeof observed,&interval);
    InterlockedDecrement(&pipe_waiters);
    return status && status!=0x102?fail(EIO):0;
}

void rt_set_io(rt_input_fn in,rt_output_fn out)
{
    input=in;
    output=out;
}
int rt_is_null(int fd){return fd>=0 && fd<FDS && object_kind[fd]==RT_NULL;}
int rt_is_random(int f){return f>=0 && f<FDS && object_kind[f]==RT_RANDOM;}
static int valid(int f){return f>=0 && f<FDS && (terminal[f] || files[f]!=NULL || rt_is_null(f) || rt_is_random(f));}
int rt_is_regular(int fd){return valid(fd) && object_kind[fd]==RT_REGULAR;}
int isatty(int f)
{
    if(!valid(f)){errno=EBADF;return 0;}
    if(!has_tty || (!tty_input(terminal[f]) && !tty_output(terminal[f]))){errno=ENOTTY;return 0;}
    return 1;
}
int close(int f)
{
    if(!valid(f)) return fail(EBADF);
    int pipe_closed=files[f] && !object_kind[f];
    if(files[f] && NtClose(files[f])<0) return fail(EIO);
    if(fifos[f]){fifo_release(fifos[f]);fifos[f]=NULL;}
    if(channels[f]){--channels[f]->refs;channels[f]=NULL;}
    forget_records(f);
    files[f]=NULL;
    advisory[f].group=0;
    advisory[f].owner=0;
    access_flags[f]=descriptor_flags[f]=0;
    int input_closed=has_tty && tty_input(terminal[f]);
    if(f==git_input) git_input=-1;
    terminal[f]=object_kind[f]=0;
    if(pipe_closed) pipe_changed();
    if(input_closed && rt_read_ready){
        for(int i=0;i<FDS;i++) if(tty_input(terminal[i])) return 0;
        if(NtClose(rt_read_ready)<0) _exit(118);
        rt_read_ready=NULL;
    }
    return 0;
}
static int tcp_fd(int f)
{
    return valid(f) && (rt_datagram(f) || object_kind[f]==RT_TCP4 || object_kind[f]==RT_TCP6 || object_kind[f]==RT_LOCAL);
}

/* socketpair uses a duplex pipe. A normal pipe only has one-way ends. */
int rt_is_socketpair(int fd)
{
    return valid(fd) && !object_kind[fd] && !terminal[fd] && files[fd] &&
           (access_flags[fd]&O_ACCMODE)==O_RDWR;
}

int rt_socket_kind(int fd)
{
    if(!valid(fd)) return fail(EBADF);
    if(tcp_fd(fd) || rt_is_socketpair(fd)) return 0;
    return fail(ENOTSOCK);
}

static int vacant(int start)
{
    while(start<FDS && valid(start)) ++start;
    return start;
}

int dup2(int fd,int to)
{
    if(!valid(fd) || to<0 || to>=FDS) return fail(EBADF);
    if(fd==to) return fd;
    HANDLE h=NULL;
    if(files[fd] && NtDuplicateObject(SELF,files[fd],SELF,&h,0,0,DUPLICATE_SAME_ACCESS)<0)
        return fail(EMFILE);
    if(valid(to) && close(to)){
        if(h) NtClose(h);
        return -1;
    }
    files[to]=h;
    if(object_kind[fd]==RT_REGULAR){
        if(!advisory[fd].group) advisory[fd].group=++next_group;
        advisory[to]=advisory[fd];
    }
    terminal[to]=terminal[fd];
    object_kind[to]=object_kind[fd];
    fifos[to]=fifos[fd];
    if(fifos[to]) ++fifos[to]->refs;
    channels[to]=channels[fd];
    if(channels[to]) ++channels[to]->refs;
    access_flags[to]=access_flags[fd];
    descriptor_flags[to]=0;
    return to;
}

int dup(int fd)
{
    if(!valid(fd)) return fail(EBADF);
    int to=vacant(0);
    return to==FDS?fail(EMFILE):dup2(fd,to);
}

API NtLockFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PLARGE_INTEGER,PLARGE_INTEGER,ULONG,BOOLEAN,BOOLEAN);
API NtUnlockFile(HANDLE,PIO_STATUS_BLOCK,PLARGE_INTEGER,PLARGE_INTEGER,ULONG);
API NtSetInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);

/* Keep the completion mode on the actual byte pipe. Duplicates and fork
   children then see the same open file description without a shadow table. */
static int pipe_flags(int fd,int set,int flags)
{
    struct { ULONG read_mode,completion_mode; } info={0};
    IO_STATUS_BLOCK io={0};
    FILE_INFORMATION_CLASS type=(FILE_INFORMATION_CLASS)23; /* FilePipeInformation */
    if(set){
        info.completion_mode=!!(flags&O_NONBLOCK);
        NTSTATUS s=NtSetInformationFile(files[fd],&io,&info,sizeof info,type);
        if((ULONG)s==0xc0000022) return fail(EACCES);
        return s?fail(EINVAL):0;
    }
    if(NtQueryInformationFile(files[fd],&io,&info,sizeof info,type) ||
       io.Information!=sizeof info || info.read_mode || info.completion_mode>1) return fail(EIO);
    return (access_flags[fd]&O_ACCMODE)|(info.completion_mode?O_NONBLOCK:0);
}

static int lock_bytes(HANDLE h,int type,off_t start,off_t len,BOOLEAN immediate)
{
    LARGE_INTEGER at={.QuadPart=start},size={.QuadPart=len};
    IO_STATUS_BLOCK io={0};
    NTSTATUS s=type==F_UNLCK?NtUnlockFile(h,&io,&at,&size,0):
        NtLockFile(h,NULL,NULL,NULL,&io,&at,&size,0,immediate,type==F_WRLCK);
    if(s==0x103){
        if(NtWaitForSingleObject(h,FALSE,NULL)) _exit(118);
        s=io.Status;
    }
    if((ULONG)s==0xc0000054 || (ULONG)s==0xc0000055) return fail(EAGAIN);
    if((ULONG)s==0xc0000022) return fail(EACCES);
    if((ULONG)s==0xc000007e) return fail(EINVAL);
    return s?fail(EIO):0;
}

/* Lock a byte outside the representable data range. Normal I/O and
   fcntl locks remain independent. No second file open or pathname lookup. */
int rt_flock(int fd,int type,int immediate)
{
    HANDLE h=rt_file(fd);
    if(!h) return -1;
    pid_t owner=getpid();
    int held=advisory[fd].owner==owner?advisory[fd].type:F_UNLCK;
    if(held==type) return 0;
    if(held!=F_UNLCK && lock_bytes(h,F_UNLCK,INT64_MAX,1,TRUE)) return -1;
    int rc=type==F_UNLCK?0:lock_bytes(h,type,INT64_MAX,1,(BOOLEAN)immediate);
    for(int i=0;i<FDS;i++){
        if(i!=fd && (!advisory[fd].group || advisory[fd].group!=advisory[i].group)) continue;
        advisory[i].owner=rc || type==F_UNLCK?0:owner;
        advisory[i].type=type;
    }
    return rc;
}

/* Reserve one non-data byte next to flock's sentinel. Serialize short
   conversions between Nixspan handles. Never wait for another holder
   of a data range while owning this byte. */
#define RANGE_GUARD (INT64_MAX-1)
#define RANGE_END (RANGE_GUARD/2)

static void release_bytes(HANDLE h,off_t start,off_t len)
{
    if(lock_bytes(h,F_UNLCK,start,len,TRUE)) _exit(118);
}

/* A query for another reader must not release our real read lock, even
   momentarily. Nixspan readers mirror the interval above the data range.
   The conversion guard protects the bookkeeping, not the file contents.
   External NT locks still arbitrate every acquisition on the real bytes. */
static int grant_record(HANDLE h,int type,off_t start,off_t len)
{
    if(lock_bytes(h,type,start,len,TRUE)) return -1;
    if(type==F_RDLCK && lock_bytes(h,type,RANGE_END+start,len,TRUE)){
        int error=errno;
        release_bytes(h,start,len);
        return fail(error);
    }
    return 0;
}

static void release_record(HANDLE h,const Record *r)
{
    off_t len=r->end-r->start;
    if(r->type==F_RDLCK) release_bytes(h,RANGE_END+r->start,len);
    release_bytes(h,r->start,len);
}

static int probe_range(HANDLE h,struct flock *q,off_t start,off_t len)
{
    if(!lock_bytes(h,q->l_type,start,len,TRUE)){
        release_bytes(h,start,len);
        q->l_type=F_UNLCK;
        return 0;
    }
    if(errno!=EAGAIN) return -1;
    int type=F_WRLCK;
    if(q->l_type==F_WRLCK){
        if(!lock_bytes(h,F_RDLCK,start,len,TRUE)){
            release_bytes(h,start,len);
            type=F_RDLCK;
        }else if(errno!=EAGAIN) return -1;
    }
    /* NT reports a conflict, not a process identifier. Never enumerate
       other processes. Report the tested interval and an unknown owner. */
    *q=(struct flock){.l_type=(short)type,.l_whence=SEEK_SET,.l_start=start,
                      .l_len=len==RANGE_END-start?0:len,.l_pid=-1};
    return 0;
}

/* Probe only the gaps between our own grants. For a write query over
   our read grant, temporarily remove just its mirror under RANGE_GUARD.
   The real read lock stays in place throughout the query. */
static int query_range(HANDLE h,unsigned long long group,struct flock *q,
                       off_t start,off_t end)
{
    while(start<end){
        const Record *held=NULL;
        off_t next=end;
        for(int i=0;i<MAX_RECORDS;i++){
            const Record *r=records+i;
            if(r->group!=group || r->end<=start) continue;
            if(r->start>start){
                if(r->start<next) next=r->start;
            }else{
                held=r;
                if(r->end<next) next=r->end;
                break;
            }
        }
        if(!held || (held->type==F_RDLCK && q->l_type==F_WRLCK)){
            struct flock part=*q;
            if(held) release_bytes(h,RANGE_END+held->start,held->end-held->start);
            int rc=probe_range(h,&part,held?RANGE_END+start:start,next-start);
            int saved=errno;
            if(held && lock_bytes(h,F_RDLCK,RANGE_END+held->start,held->end-held->start,TRUE))
                _exit(118);
            if(rc) return fail(saved);
            if(part.l_type!=F_UNLCK){
                part.l_start=start;
                part.l_len=next==RANGE_END?0:next-start;
                *q=part;
                return 0;
            }
        }
        start=next;
    }
    q->l_type=F_UNLCK;
    return 0;
}

/* Records in one group never overlap. A replacement therefore leaves at
   most two tails. Reserve all slots before releasing a single NT range. */
static int change_range(HANDLE h,unsigned long long group,struct flock *q,
                        off_t start,off_t len,int query)
{
    off_t end=start+len;
    if(query) return query_range(h,group,q,start,end);
    Record *old[MAX_RECORDS],parts[3];
    int count=0,used=0,available=0;
    for(int i=0;i<MAX_RECORDS;i++){
        Record *r=records+i;
        if(!r->group){available++;continue;}
        if(r->group!=group || r->end<=start || r->start>=end) continue;
        if(r->type==q->l_type && r->start<=start && r->end>=end) return 0;
        old[count++]=r;
        if(r->start<start) parts[used++]=(Record){group,r->start,start,r->type};
        if(r->end>end) parts[used++]=(Record){group,end,r->end,r->type};
    }
    if(q->l_type!=F_UNLCK) parts[used++]=(Record){group,start,end,q->l_type};
    if(used>available+count) return fail(ENOLCK);
    if(count && q->l_type!=F_UNLCK){
        /* Refuse a known conflict while all the original locks are intact. */
        struct flock probe=*q;
        if(query_range(h,group,&probe,start,end)) return -1;
        if(probe.l_type!=F_UNLCK) return fail(EAGAIN);
    }

    /* Windows requires unlocks to match a previous grant exactly. Keep
       the original table intact until every replacement is held. */
    /* Shared replacements can overlap our reads. Acquire these first so
       a non-Nixspan writer cannot slip into either retained tail. */
    int keep_reads=q->l_type!=F_WRLCK;
    for(int i=0;i<count;i++) if(old[i]->type!=F_RDLCK) keep_reads=0;
    if(!keep_reads) for(int i=0;i<count;i++) release_record(h,old[i]);
    for(int i=0;i<used;i++){
        Record *r=parts+i;
        if(!grant_record(h,r->type,r->start,r->end-r->start)) continue;
        int saved=errno;
        while(i) release_record(h,&parts[--i]);
        if(keep_reads) return fail(saved);
        for(int j=0;j<count;j++){
            Record *prior=old[j];
            if(grant_record(h,prior->type,prior->start,prior->end-prior->start)){
                /* A non-participating NT client may have raced the conversion. */
                prior->group=0;
                saved=EIO;
            }
        }
        return fail(saved);
    }
    for(int i=0;i<count;i++){
        if(keep_reads) release_record(h,old[i]);
        old[i]->group=0;
    }
    for(int i=0;used && i<MAX_RECORDS;i++)
        if(!records[i].group) records[i]=parts[--used];
    return 0;
}

static int range_lock(int fd,struct flock *lock,int cmd)
{
    if(!lock) return fail(EFAULT);
    HANDLE h=rt_file(fd);
    if(!h) return -1;
    int access=access_flags[fd]&O_ACCMODE;
    if(cmd!=F_GETLK && ((lock->l_type==F_WRLCK && access==O_RDONLY) ||
       (lock->l_type==F_RDLCK && access==O_WRONLY))) return fail(EBADF);
    if(lock->l_type!=F_WRLCK && lock->l_type!=F_RDLCK &&
       (lock->l_type!=F_UNLCK || cmd==F_GETLK)) return fail(EINVAL);
    off_t base=0;
    if(lock->l_whence==SEEK_CUR){
        base=lseek(fd,0,SEEK_CUR);
        if(base<0) return -1;
    }else if(lock->l_whence==SEEK_END){
        struct stat st;
        if(fstat(fd,&st)) return -1;
        base=st.st_size;
    }else if(lock->l_whence!=SEEK_SET) return fail(EINVAL);
    if(lock->l_start>INT64_MAX-base) return fail(EOVERFLOW);
    off_t start=base+lock->l_start,len=lock->l_len;
    if(start<0 || len < -start) return fail(EINVAL);
    if(len<0){start+=len;len=-len;}
    if(start>=RANGE_END || len>RANGE_END-start) return fail(EOVERFLOW);
    if(!len) len=RANGE_END-start;
    pid_t owner=getpid();
    if(record_owner!=owner){
        for(int i=0;i<MAX_RECORDS;i++) records[i].group=0;
        record_owner=owner;
    }
    if(!advisory[fd].group) advisory[fd].group=++next_group;
    for(int delay=1;;){
        if(!lock_bytes(h,F_WRLCK,RANGE_GUARD,1,TRUE)){
            int rc=change_range(h,advisory[fd].group,lock,start,len,cmd==F_GETLK);
            release_bytes(h,RANGE_GUARD,1);
            if(!rc || errno!=EAGAIN || cmd!=F_SETLKW) return rc;
        }else if(errno!=EAGAIN || (cmd!=F_SETLKW && delay>4)) return -1;
        if(poll(NULL,0,delay)<0) return -1;
        if(delay<16) delay*=2;
    }
}

int fcntl(int fd,int cmd,...)
{
    if(!valid(fd)) return fail(EBADF);
    if(cmd==F_GETFD) return descriptor_flags[fd];
    if(cmd==F_GETFL && fifos[fd]) return fifos[fd]->flags;
    if(cmd==F_GETFL) return rt_pipe_handle(fd)?pipe_flags(fd,0,0):access_flags[fd];
    if(cmd==F_GETLK || cmd==F_SETLK || cmd==F_SETLKW){
        va_list args;
        va_start(args,cmd);
        struct flock *range=va_arg(args,struct flock *);
        va_end(args);
        return range_lock(fd,range,cmd);
    }
    if(cmd!=F_SETFL && cmd!=F_SETFD && cmd!=F_DUPFD && cmd!=F_DUPFD_CLOEXEC) return fail(EINVAL);
    va_list args;
    va_start(args,cmd);
    int arg=va_arg(args,int);
    va_end(args);
    if(cmd==F_SETFL){
        if(arg&~(O_NONBLOCK|O_ACCMODE)) return fail(EINVAL);
        if(fifos[fd]){
            fifos[fd]->flags=(access_flags[fd]&O_ACCMODE)|(arg&O_NONBLOCK);
            return 0;
        }
        if(rt_pipe_handle(fd)) return pipe_flags(fd,1,arg);
        if(!tcp_fd(fd)) return fail(EINVAL);
        access_flags[fd]=O_RDWR|(arg&O_NONBLOCK);
        return 0;
    }
    if(cmd==F_SETFD){
        if(arg&~FD_CLOEXEC) return fail(EINVAL);
        descriptor_flags[fd]=arg;
        return 0;
    }
    if(arg<0 || arg>=FDS) return fail(EINVAL);
    int to=vacant(arg);
    if(to==FDS) return fail(EMFILE);
    if(dup2(fd,to)<0) return -1;
    if(cmd==F_DUPFD_CLOEXEC) descriptor_flags[to]=FD_CLOEXEC;
    return to;
}

int rt_inherit(HANDLE h,BOOLEAN yes)
{
    static struct { BOOLEAN inherit,protect; } attr;
    attr.inherit=yes;
    return NtSetInformationObject(h,4,&attr,sizeof(attr))<0;
}

HANDLE rt_pipe_handle(int fd)
{
    return valid(fd) && !object_kind[fd]?files[fd]:NULL;
}

int rt_available(void)
{
    return vacant(0)<FDS;
}

/* /dev/tty only aliases the console capabilities this command still has.
   Never turn a redirected byte stream into a console or acquire a new one. */
int rt_open_tty(int flags)
{
    if(rt_separate_session()) return fail(ENXIO);
    int access=flags&O_ACCMODE;
    if((flags&~(O_ACCMODE|O_CLOEXEC)) || access==O_ACCMODE) return fail(EINVAL);
    int in=0,out=0;
    if(has_tty) for(int i=0;i<FDS;i++){
        if(tty_input(terminal[i])) in=NS_INPUT;
        int sink=tty_output(terminal[i]);
        if(!out || sink==NS_OUTPUT) out=sink;
    }
    if((access!=O_WRONLY && !in) || (access!=O_RDONLY && !out)) return fail(ENXIO);
    int fd=vacant(0);
    if(fd==FDS) return fail(EMFILE);
    terminal[fd]=access==O_RDONLY?in:access==O_WRONLY?out:out==NS_OUTPUT?TTY_RDWR_OUT:TTY_RDWR_ERR;
    access_flags[fd]=access;
    descriptor_flags[fd]=(flags&O_CLOEXEC)?FD_CLOEXEC:0;
    return fd;
}

static int attach(HANDLE h,int flags,int kind)
{
    int i=vacant(0);
    if(i<FDS){
        object_kind[i]=kind;
        access_flags[i]=flags&(O_ACCMODE|O_APPEND|(kind==RT_REGULAR?O_NONBLOCK:0));
        descriptor_flags[i]=flags&O_CLOEXEC?FD_CLOEXEC:0;
        files[i]=h;
        return i;
    }
    if(h) NtClose(h);
    return fail(EMFILE);
}

static Fifo *new_fifo(int flags,const BYTE *key,const struct stat *st,int importing)
{
    Fifo *f=calloc(1,sizeof *f);
    if(!f){errno=ENOMEM;return NULL;}
    f->refs=1;
    f->flags=flags&(O_ACCMODE|O_NONBLOCK);
    f->info=*st;
    if(fifo_name(f,key) || fifo_join(f,importing)){
        fifo_release(f);
        return NULL;
    }
    return f;
}

int rt_attach_fifo(HANDLE h,int flags,const BYTE *key,const struct stat *st)
{
    Fifo *f=new_fifo(flags,key,st,0);
    if(!f){NtClose(h);return -1;}
    int fd=attach(h,flags,RT_FIFO);
    if(fd<0) fifo_release(f);
    else fifos[fd]=f;
    return fd;
}

int rt_attach(HANDLE h,int flags){return attach(h,flags,RT_REGULAR);}
int rt_attach_random(void){return attach(NULL,O_RDONLY|O_CLOEXEC,RT_RANDOM);}
int rt_attach_null(int flags){return attach(NULL,flags,RT_NULL);}

HANDLE rt_file(int fd)
{
    if(!rt_is_regular(fd)){
        errno=valid(fd)?ESPIPE:EBADF;
        return NULL;
    }
    return files[fd];
}


typedef struct {
    ULONG magic,parent;
    struct { HANDLE h; int access,file; } fd[FDS];
    NsMounts mounts;
    TtyPort tty;
    HANDLE read_ready;
    ClientKey clients;
} FdMap;

/* Values 2 through 1+STREAM_ERR describe terminal endpoints without a file handle. */
enum { FD_MAP=0x3544464e, FD_SHELL_MAP=0x5344464e, MAP_NULL=2+STREAM_ERR };
/* A shell re-exec can retain the session it already owns. Keep this
   extension out of ordinary descriptor maps and worker mailboxes. */
typedef struct { FdMap fds; NxEndpoint endpoint; } ShellMap;
static ShellMap outgoing;
/* Keep the queue and its live endpoints across image replacement. The
   receiving runtime derives their names independently from the marker. */
typedef struct { FdMap base; ULONG length; HANDLE hold[FDS][3]; } FifoMap;
typedef struct { FifoMap map; NxEndpoint endpoint; } FifoShellMap;
static FifoShellMap fifo_out;
static int shell_session;

static int installed_shell(void)
{
    static const WCHAR worker[]=L"\\bin\\nxworker.exe";
    if(!rt_shell_image || !rt_mounts.count || rt_mounts.entry[0].key[1]) return 0;
    const WCHAR *base=rt_mounts.entry[0].base;
    const WCHAR *image=rt_shell_image->Buffer;
    size_t n=rt_shell_image->Length/sizeof(WCHAR),i=0;
    while(i<n && base[i] && image[i]==base[i]) i++;
    return !base[i] && n-i==ARRAYSIZE(worker)-1 &&
           !memcmp(image+i,worker,sizeof worker-sizeof(WCHAR));
}

void rt_continue_shell(UNICODE_STRING *data)
{
    if(!shell_session || !rt_endpoint.server ||
       outgoing.fds.magic!=FD_SHELL_MAP || !installed_shell()) return;
    if(data->Length==sizeof(FifoMap) && fifo_out.map.length==sizeof(FdMap)){
        fifo_out.endpoint=rt_endpoint;
        data->MaximumLength=data->Length=sizeof fifo_out;
        return;
    }
    if(data->Length!=sizeof(FdMap)) return;
    outgoing.endpoint=rt_endpoint;
    data->Buffer=(PWSTR)&outgoing;
    data->MaximumLength=data->Length=sizeof outgoing;
}

API NtDuplicateObject(HANDLE,HANDLE,HANDLE,PHANDLE,ACCESS_MASK,ULONG,ULONG);
static int send_fd(HANDLE child,HANDLE *value)
{
    HANDLE source=*value;
    return !source || !NtDuplicateObject(SELF,source,child,value,0,OBJ_INHERIT,DUPLICATE_SAME_ACCESS);
}

static int send_map(NxToolMailbox *box,HANDLE child,FifoMap *full)
{
    FdMap *temp=&full->base;
    for(int i=0;i<FDS;i++) if(!send_fd(child,&temp->fd[i].h)) return 0;
    TtyPort *t=&temp->tty;
    if(t->magic && (!send_fd(child,&t->section) || !send_fd(child,&t->request) ||
       !send_fd(child,&t->reply) || !send_fd(child,&t->guard) || !send_fd(child,&t->groups) ||
       !send_fd(child,&temp->read_ready))) return 0;
    if(box->size==sizeof *full)
        for(int i=0;i<FDS;i++) for(int j=0;j<3;j++)
            if(!send_fd(child,&full->hold[i][j])) return 0;
    memcpy(box->transfer,full,box->size);
    return 1;
}

/* Build a child-only descriptor map. A dup2 action clears FD_CLOEXEC on
   its destination, and every copy receives its own handle in the worker. */
int rt_copy_spawn(NxToolMailbox *box,HANDLE child,const int *sources)
{
    FifoMap full={0};
    FdMap *map=&full.base;
    map->magic=FD_MAP;
    map->parent=(ULONG)getpid();
    map->mounts=rt_mounts;
    for(int i=0;i<FDS;i++){
        int fd=sources[i];
        if(fd==-1) continue;
        if(fd==-2){
            if(descriptor_flags[i]&FD_CLOEXEC || !valid(i)) continue;
            fd=i;
        }
        if(!valid(fd)) return 0;
        if(rt_is_null(fd)){
            map->fd[i].file=MAP_NULL;
            map->fd[i].access=access_flags[fd];
        }else if(has_tty && terminal[fd]){
            map->fd[i].file=1+terminal[fd];
            if(tty_input(terminal[fd])) map->read_ready=rt_read_ready;
            map->tty=*rt_tty_port();
            map->tty.parent=map->parent;
        }else{
            if(!files[fd]) return 0;
            Fifo *f=fifos[fd];
            if(f){
                full.length=sizeof(FdMap);
                full.hold[i][0]=f->section;
                full.hold[i][1]=f->end[0];
                full.hold[i][2]=f->end[1];
            }
            map->fd[i].h=files[fd];
            map->fd[i].access=f?f->flags:access_flags[fd];
            map->fd[i].file=object_kind[fd];
        }
    }
    box->size=!map->tty.magic?offsetof(FdMap,tty):
        (map->read_ready?offsetof(FdMap,clients):offsetof(FdMap,read_ready));
    if(full.length){
        full.length=box->size;
        box->size=sizeof full;
    }
    return send_map(box,child,&full);
}

int rt_copy_map(NxToolMailbox *box,HANDLE child,const UNICODE_STRING *data)
{
    _Static_assert(sizeof(FifoMap)<=sizeof box->transfer,"descriptor map");
    FifoMap full={0};
    FdMap *temp=&full.base;
    if(data->Length==sizeof(TtyPort)){
        temp->magic=FD_MAP;
        temp->parent=(ULONG)getpid();
        temp->mounts=rt_mounts;
        temp->tty=*(TtyPort *)data->Buffer;
        temp->tty.magic=TTY_MAGIC;
        temp->tty.parent=temp->parent;
        for(int i=0;i<3;i++) temp->fd[i].file=2+i;
        box->size=offsetof(FdMap,read_ready);
    }else{
        if(data->Length>sizeof(FdMap) && data->Length!=sizeof full) return 0;
        memcpy(&full,data->Buffer,data->Length);
        box->size=data->Length;
        /* git remote-https runs through git before git-remote-https.
           Only forward the saved reader along this native tool chain. */
        if(git_tool && git_input>=0 && terminal[git_input]==NS_INPUT &&
           temp->tty.magic && temp->fd[0].h && temp->fd[1].h &&
           temp->fd[2].file==1+NS_ERROR && !rt_separate_session() &&
           (!memcmp(box->tool,L"git",sizeof L"git") ||
            !memcmp(box->tool,L"git-remote-http",sizeof L"git-remote-http") ||
            !memcmp(box->tool,L"git-remote-https",sizeof L"git-remote-https"))){
            temp->fd[git_input].file=1+NS_INPUT;
            temp->fd[git_input].access=O_CLOEXEC;
            temp->read_ready=rt_read_ready;
            ULONG *length=box->size==sizeof full?&full.length:&box->size;
            if(rt_read_ready && *length==offsetof(FdMap,read_ready))
                *length=offsetof(FdMap,clients);
        }
    }
    return send_map(box,child,&full);
}


int rt_clean_handles(void)
{
    static struct {
        ULONG_PTR count,reserved;
        struct {
            HANDLE value;
            ULONG_PTR handles,pointers;
            ULONG access,type,attributes,reserved;
        } entry[512];
    } snapshot;
    if(NtQueryInformationProcess(SELF,(PROCESSINFOCLASS)51,&snapshot,sizeof snapshot,NULL)<0 ||
       snapshot.count>512) return fail(EACCES);
    for(ULONG_PTR j=0;j<snapshot.count;j++)
        if(snapshot.entry[j].attributes&OBJ_INHERIT) return fail(EACCES);
    return 0;
}

/* Output-only mappings need the terminal port, but must not be able to
   consume a pending cooked-input notification. */
static void inherit_terminal(const TtyPort *port,HANDLE reader,BOOLEAN enable)
{
    rt_tty_inherit(port,enable);
    if(reader && rt_inherit(reader,enable)) _exit(118);
}

void rt_end_transfer(void)
{
    if(fifo_out.map.length){
        for(int i=0;i<FDS;i++) for(int j=0;j<3;j++)
            if(fifo_out.map.hold[i][j]) NtClose(fifo_out.map.hold[i][j]);
        RtlSecureZeroMemory(&fifo_out,sizeof fifo_out);
    }
    if(outgoing.endpoint.server) RtlSecureZeroMemory(&outgoing.endpoint,sizeof outgoing.endpoint);
    if(outgoing.fds.tty.magic){
        inherit_terminal(&outgoing.fds.tty,outgoing.fds.read_ready,FALSE);
        outgoing.fds.tty.magic=0;
    }
    outgoing.fds.read_ready=NULL;
    for(int i=0;i<FDS;i++){
        HANDLE h=outgoing.fds.fd[i].h;
        if(h && rt_inherit(h,FALSE)) _exit(118);
        outgoing.fds.fd[i].h=NULL;
        outgoing.fds.fd[i].file=0;
    }
}

/* Only an installed Native adapter or the interpreter itself receives the
   host address. Keep the existing wire sizes for ordinary Native tools. */
int rt_begin_transfer(UNICODE_STRING *data,int same,const char *name)
{
    /* Only an exec of the installed shell itself retains /bin lookup. */
    outgoing.fds.magic=rt_shell_image && same?FD_SHELL_MAP:FD_MAP;
    outgoing.fds.parent=(ULONG)getpid();
    outgoing.fds.mounts=rt_mounts;
    if(rt_clean_handles()) return -1;
    int bridge=rt_shell_image && client_enabled(&clients) && (same || client_command(name));
    int any=0,tty=0;
    for(int i=0;i<(bridge && !same?3:FDS);i++){
        if(descriptor_flags[i]&FD_CLOEXEC) continue;
        if(rt_is_null(i)){
            outgoing.fds.fd[i].file=MAP_NULL;
            outgoing.fds.fd[i].access=access_flags[i];
            continue;
        }
        if(has_tty && terminal[i]){
            outgoing.fds.fd[i].file=1+terminal[i];
            if(tty_input(terminal[i])) outgoing.fds.read_ready=rt_read_ready;
            tty=1;
            continue;
        }
        if(!files[i]) continue;
        if(fifos[i]){
            Fifo *f=fifos[i];
            HANDLE pins[]={f->section,f->end[0],f->end[1]};
            fifo_out.map.length=sizeof(FdMap);
            for(int j=0;j<3;j++) if(pins[j] &&
               NtDuplicateObject(SELF,pins[j],SELF,&fifo_out.map.hold[i][j],
                                 0,OBJ_INHERIT,DUPLICATE_SAME_ACCESS)<0){
                rt_end_transfer();
                return fail(EIO);
            }
        }
        if(rt_inherit(files[i],TRUE)){
            rt_end_transfer();
            return fail(EIO);
        }
        outgoing.fds.fd[i].h=files[i];
        outgoing.fds.fd[i].access=fifos[i]?fifos[i]->flags:access_flags[i];
        outgoing.fds.fd[i].file=object_kind[i];
        any=1;
    }
    if(tty){
        outgoing.fds.tty=*rt_tty_port();
        outgoing.fds.tty.parent=outgoing.fds.parent;
        inherit_terminal(&outgoing.fds.tty,outgoing.fds.read_ready,TRUE);
        any=1;
    }
    data->Buffer=(PWSTR)&outgoing.fds;
    USHORT size=!tty?offsetof(FdMap,tty):
        (outgoing.fds.read_ready?offsetof(FdMap,clients):offsetof(FdMap,read_ready));
    if(bridge){
        if(!tty) outgoing.fds.tty=(TtyPort){0};
        outgoing.fds.clients=clients;
        size=sizeof outgoing.fds;
    }
    if(fifo_out.map.length){
        memcpy(&fifo_out.map.base,&outgoing.fds,size);
        fifo_out.map.length=size;
        data->Buffer=(PWSTR)&fifo_out;
        size=sizeof(FifoMap);
    }
    data->MaximumLength=data->Length=size;
    return any;
}

/* Describe existing endpoints, never an arbitrary descriptor table.
   The broker checks the actual objects before starting a console client. */
int rt_client_streams(ClientKey *key,ClientRequest *request)
{
    if(rt_shell_image) return fail(EACCES);
    return rt_console_streams(key,request);
}

int rt_console_streams(ClientKey *key,ClientRequest *request)
{
    if(!client_enabled(&clients)) return fail(EACCES);
    for(int i=0;i<3;i++){
        if(!valid(i) || (descriptor_flags[i]&FD_CLOEXEC)) return fail(EBADF);
        ULONG kind;
        if(terminal[i]){
            if(!has_tty) return fail(EBADF);
            int port=duplex_tty(terminal[i])?(i?tty_output(terminal[i]):NS_INPUT):terminal[i];
            if(port==NS_INPUT){
                pid_t group=getpgrp();
                if(group<=0 || tcgetpgrp(i)!=group) return fail(EIO);
            }
            kind=port<STREAM_IN?(ULONG)port:NS_STREAM_IN+(ULONG)(port-STREAM_IN);
        }else{
            if((access_flags[i]&O_ACCMODE)!=(i?O_WRONLY:O_RDONLY)) return fail(EBADF);
            if(rt_is_null(i)) kind=CLIENT_NUL;
            else if(object_kind[i]==RT_REGULAR)
                kind=!i?NS_READ_FILE:access_flags[i]&O_APPEND?NS_APPEND_FILE:NS_WRITE_FILE;
            else kind=i?NS_WRITER:NS_READER;
        }
        request->kind[i]=kind;
        request->streams[i]=files[i];
    }
    *key=clients;
    return 0;
}

void rt_drop_fds(void)
{
    for(int i=0;i<FDS;i++) if(valid(i) && close(i)) _exit(118);
}

void rt_drop_terminal(void)
{
    for(int i=0;i<FDS;i++) if(terminal[i] && close(i)) _exit(118);
    has_tty=0;
    clients=(ClientKey){0};
    rt_set_io(NULL,NULL);
}

/* A file must be synchronous, non-inheritable, non-directory and usable
   for exactly the requested direction. Never adopt unknown handle types. */
static int receive_file(HANDLE h,int fd,ULONG kind)
{
    struct { BOOLEAN inherit,protect; } attr;
    IO_STATUS_BLOCK io={0};
    FILE_STANDARD_INFORMATION info={0};
    ULONG mode,access;
    ULONG wanted=kind==NS_READ_FILE?FILE_READ_DATA:
                 kind==NS_APPEND_FILE?FILE_APPEND_DATA:FILE_WRITE_DATA;
    if(NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)<0 ||
       attr.inherit || attr.protect ||
       NtQueryInformationFile(h,&io,&mode,sizeof mode,(FILE_INFORMATION_CLASS)16) ||
       io.Information!=sizeof mode || !(mode&FILE_SYNCHRONOUS_IO_NONALERT) ||
       NtQueryInformationFile(h,&io,&access,sizeof access,(FILE_INFORMATION_CLASS)8) ||
       io.Information!=sizeof access || !(access&wanted) ||
       (access&(FILE_READ_DATA|FILE_WRITE_DATA))!=(wanted&(FILE_READ_DATA|FILE_WRITE_DATA)) ||
       (kind==NS_READ_FILE && (access&FILE_APPEND_DATA)) ||
       NtQueryInformationFile(h,&io,&info,sizeof info,FileStandardInformation) ||
       io.Information!=sizeof info || info.Directory) return -1;
    files[fd]=h;
    object_kind[fd]=RT_REGULAR;
    access_flags[fd]=kind==NS_READ_FILE?O_RDONLY:O_WRONLY|(kind==NS_APPEND_FILE?O_APPEND:0);
    return 0;
}

API NtSetEvent(HANDLE,PLONG);
#ifdef NX_PROMPT_TIMING
#include "lifecycle/child.h"
#endif

static int await_offer(const LaunchTicket *ticket,const volatile LaunchMailbox *box)
{
    WarmGate gate=box->gate;
    int shared=ticket->magic==NS_LATE && gate.magic==NS_SHARED_GATE;
    if((gate.magic!=NS_WARM && !shared) || gate.parent!=ticket->parent || gate.child!=(ULONG)getpid() ||
       (LONG_PTR)gate.ready<=0 || (LONG_PTR)gate.release<=0 || gate.ready==gate.release ||
       (((ULONG_PTR)gate.ready|(ULONG_PTR)gate.release)&3)) return -1;
    LARGE_INTEGER timeout={.QuadPart=-50000000LL};
#ifdef NX_POOL_CHILD
    life_ticks[4]=life_ticks[0];
    life_ticks[5]=life_counter();
#endif
    NTSTATUS status=NtSetEvent(gate.ready,NULL);
    if(!status) status=NtWaitForSingleObject(gate.release,FALSE,shared?NULL:&timeout);
#ifdef NX_PROMPT_TIMING
    life_ticks[0]=life_counter();
#endif
    NtClose(gate.ready);
    NtClose(gate.release);
    return status || rt_clean_handles()?-1:0;
}

_Static_assert(NS_FDS==RT_FDS,"descriptor limits");

static int receive_extra(const LaunchOffer *offer,const NsBinding *binding)
{
    for(int i=3;i<NS_FDS;i++){
        NsFd f=binding->extra[i-3];
        HANDLE h=f.handle;
        if(!f.kind && !h) continue;
        if(f.kind<NS_READER || f.kind>NS_APPEND_FILE || (LONG_PTR)h<=0 || ((ULONG_PTR)h&3))
            return -1;
        for(int j=0;j<3;j++) if(h==offer->stdio[j]) return -1;
        for(int j=3;j<i;j++) if(h==files[j]) return -1;
        if(f.kind>=NS_READ_FILE){
            if(receive_file(h,i,f.kind)) return -1;
        }else{
            int tmp=rt_receive_pipe(h,f.kind==NS_READER?O_RDONLY:O_WRONLY);
            if(tmp<0) return -1;
            if(tmp!=i){
                files[i]=h;
                access_flags[i]=access_flags[tmp];
                files[tmp]=NULL;
                descriptor_flags[tmp]=access_flags[tmp]=0;
            }
            descriptor_flags[i]=0;
        }
    }
    return 0;
}

static int import_map(FdMap *,ULONG);
static int receive_launch(const LaunchTicket *ticket,NsBinding **late_data)
{
#ifdef NX_LIFE_TRACE
    if(ticket->trace_version!=NS_TRACE_VERSION) return -1;
#endif
    int tool=ticket->magic==NS_TOOL;
    int late=tool || ticket->magic==NS_LATE;
    int warm=late || ticket->magic==NS_WARM;
    ULONG expected=warm?NS_LAUNCH:ticket->magic;
    if((expected!=NS_LAUNCH && expected!=NS_SHELL) || ticket->parent!=(ULONG)getppid() ||
       !ticket->name[0] || ticket->name[NS_NAME-1] || (!tool && rt_clean_handles())) return -1;
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,ticket->name);
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.ObjectName=&name;
    HANDLE section;
    if(NtOpenSection(&section,SECTION_MAP_READ,&oa)<0) return -1;
    PVOID view=NULL;
    SIZE_T size=0;
    NTSTATUS status=NtMapViewOfSection(section,SELF,&view,0,0,NULL,&size,2,0,PAGE_READONLY);
    NtClose(section);
    if(status<0) return -1;
    if(size<(tool?sizeof(NxToolMailbox):late?sizeof(NsWarmMailbox):sizeof(LaunchMailbox)) ||
       (warm && !tool && await_offer(ticket,view))){
        NtUnmapViewOfSection(SELF,view);
        return -1;
    }
    /* Validate a private snapshot. Do not consult shared memory twice. */
    rt_mounts=((volatile const LaunchMailbox *)view)->mounts;
    LaunchOffer offer=((volatile const LaunchMailbox *)view)->offer;
    ULONG parent=ticket->parent;
    FifoMap map;
    ULONG transfer_size=0;
    if(tool){
        const volatile NxToolMailbox *box=view;
        git_tool=box->tool[0]=='g' && box->tool[1]=='i' && box->tool[2]=='t' && !box->tool[3];
        parent=box->caller;
        if(!parent || parent>MAXLONG || parent==(ULONG)getpid()) return -1;
        rt_endpoint=box->endpoint;
        transfer_size=box->size;
        if(transfer_size){
            if(transfer_size!=sizeof map && transfer_size!=sizeof(FdMap) && transfer_size!=offsetof(FdMap,tty) &&
               transfer_size!=offsetof(FdMap,clients) && transfer_size!=offsetof(FdMap,read_ready)) return -1;
            for(ULONG i=0;i<transfer_size;i++) ((BYTE *)&map)[i]=box->transfer[i];
        }
    }else if(expected==NS_SHELL && size>=sizeof(NxShellMailbox)){
        rt_endpoint=((const volatile NxShellMailbox *)view)->endpoint;
        shell_session=1;
    }
    NsBinding *binding=NULL;
    if(late){
        binding=malloc(sizeof *binding);
        if(!binding){
            NtUnmapViewOfSection(SELF,view);
            return -1;
        }
        const volatile NsBinding *source=&((const volatile NsWarmMailbox *)view)->binding;
        const volatile BYTE *bytes=(const volatile BYTE *)source;
        for(size_t j=0;j<offsetof(NsBinding,text);j++) ((BYTE *)binding)[j]=bytes[j];
        if(binding->args<=NS_VECTOR && binding->env<=NS_VECTOR)
            for(ULONG j=0;j<binding->args+binding->env;j++) binding->text[j]=source->text[j];
    }
    if(NtUnmapViewOfSection(SELF,view)<0 || offer.magic!=expected ||
       offer.parent!=parent || offer.child!=(ULONG)getpid()) return -1;
    if(tool) rt_set_parent(offer.child,parent);
    if(validate_mounts()) return -1;
    if(late){
        if(!ns_valid_vectors(binding) || (!tool && !ns_valid_cwd(binding->cwd,&rt_mounts)) ||
           (tool && (binding->cwd[NS_BASE-1] || !ns_utf16(binding->cwd,NS_BASE))) ||
           rt_bind_cwd(binding->cwd)) return -1;
        *late_data=binding;
    }
    if(tool && rt_endpoint.server && remember_shell()) return -1;
    if(transfer_size) return import_map(&map.base,transfer_size);
    if(offer.magic==NS_SHELL && remember_shell()) return -1;
    if((offer.interrupt || offer.read_ready) && (!rt_shell_image || offer.kind[0]!=NS_INPUT ||
       offer.kind[1]!=NS_OUTPUT || offer.kind[2]!=NS_ERROR ||
       offer.interrupt==offer.tty.request || offer.interrupt==offer.tty.reply ||
       offer.read_ready==offer.interrupt || rt_use_interrupt(offer.interrupt) ||
       rt_use_reader(offer.read_ready,FALSE))) return -1;
    rt_drop_fds();
    for(int i=0;i<3;i++){
        ULONG kind=offer.kind[i];
        HANDLE h=offer.stdio[i];
        if(kind==NS_STREAM_IN+(ULONG)i){
            if(h) return -1;
            has_tty=1;
            terminal[i]=STREAM_IN+i;
            access_flags[i]=i?O_WRONLY:O_RDONLY;
            continue;
        }
        if(kind<=NS_ERROR){
            if(h) return -1;
            if(kind==NS_CLOSED) continue;
            if((i==0)!=(kind==NS_INPUT)) return -1;
            has_tty=1;
            terminal[i]=(int)kind;
            access_flags[i]=i?O_WRONLY:O_RDONLY;
            continue;
        }
        if(kind>NS_APPEND_FILE || (LONG_PTR)h<=0 || ((ULONG_PTR)h&3) ||
           ((i==0)!=(kind==NS_READER || kind==NS_READ_FILE))) return -1;
        for(int j=0;j<i;j++) if(offer.stdio[j]==h) return -1;
        if(kind>=NS_READ_FILE){
            if(receive_file(h,i,kind)) return -1;
            continue;
        }
        int tmp=rt_receive_pipe(h,i?O_WRONLY:O_RDONLY);
        if(tmp<0) return -1;
        files[i]=h;
        access_flags[i]=access_flags[tmp];
        files[tmp]=NULL;
        descriptor_flags[tmp]=access_flags[tmp]=0;
    }
    if(late && receive_extra(&offer,binding)) return -1;
    return has_tty?rt_receive_tty(&offer.tty):rt_clean_handles();
}

int rt_import_fds(NsBinding **late_data)
{
    typedef struct { BYTE prefix[0xe0]; UNICODE_STRING data; } Params;
    Params *p=(Params *)NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters;
    if(!p->data.Length) return 0;
    if(!p->data.Buffer || p->data.Length>p->data.MaximumLength) return -1;
    _Static_assert(sizeof(TtyPort)<sizeof(LaunchTicket) && sizeof(LaunchTicket)<sizeof(ClientTicket) &&
                   sizeof(ClientTicket)<offsetof(FdMap,tty),"distinct transfer formats");
    if(p->data.Length==sizeof(LaunchTicket)) return receive_launch((const LaunchTicket *)p->data.Buffer,late_data);
    if(p->data.Length==sizeof(ClientTicket)){
        const ClientTicket *ticket=(const ClientTicket *)p->data.Buffer;
        if(ticket->shell.magic!=NS_SHELL || !client_enabled(&ticket->clients) ||
           receive_launch(&ticket->shell,late_data)) return -1;
        clients=ticket->clients;
        return 0;
    }
    if(p->data.Length==sizeof(TtyPort)){
        if(rt_import_tty((const TtyPort *)p->data.Buffer)) return -1;
        has_tty=1;
        return 0;
    }
    if(p->data.Length==sizeof(ShellMap) || p->data.Length==sizeof(FifoShellMap)){
        int fifo=p->data.Length==sizeof(FifoShellMap);
        FdMap *map=(FdMap *)p->data.Buffer;
        NxEndpoint *endpoint=fifo?&((FifoShellMap *)map)->endpoint:&((ShellMap *)map)->endpoint;
        if(map->magic!=FD_SHELL_MAP || !endpoint->server ||
           endpoint->pipe[ARRAYSIZE(endpoint->pipe)-1] ||
           (fifo && ((FifoMap *)map)->length!=sizeof(FdMap)) ||
           import_map(map,fifo?sizeof(FifoMap):sizeof(FdMap)) || !installed_shell()) return -1;
        rt_endpoint=*endpoint;
        RtlSecureZeroMemory(endpoint,sizeof *endpoint);
        shell_session=1;
        return 0;
    }
    if(import_map((FdMap *)p->data.Buffer,p->data.Length)) return -1;
    rt_native_waiter=1;
    return 0;
}

/* Git transports and Python virtual environments can re-enter through a
   shell with an ordinary descriptor map. Enable /bin lookup only for the
   installed images. Never trust argv[0] or pass the console broker. */
static void installed_tool_lookup(void)
{
    static const WCHAR *const paths[]={
        L"\\bin\\git.exe",L"\\bin\\git-upload-pack.exe",
        L"\\bin\\git-receive-pack.exe",L"\\bin\\git-upload-archive.exe",
        L"\\bin\\python.exe",L"\\bin\\python3.exe"
    };
    if(!rt_mounts.count || rt_mounts.entry[0].key[1] || remember_shell()) return;
    const WCHAR *base=rt_mounts.entry[0].base,*image=rt_shell_image->Buffer;
    size_t n=rt_shell_image->Length/2,i=0;
    while(i<n && base[i] && image[i]==base[i]) i++;
    if(!base[i]){
        for(size_t j=0;j<ARRAYSIZE(paths);j++){
            size_t k=0;
            while(i+k<n && paths[j][k] && paths[j][k]==image[i+k]) k++;
            if(i+k==n && !paths[j][k]) return;
        }
    }
    rt_shell_image=NULL;
}

static int import_map(FdMap *map,ULONG length)
{
    FifoMap *full=length==sizeof(FifoMap)?(FifoMap *)map:NULL;
    if(full) length=full->length;
    int bridge=length==sizeof(FdMap);
    int reader=bridge?map->read_ready!=NULL:length==offsetof(FdMap,clients);
    int extended=bridge?map->tty.magic!=0:reader || length==offsetof(FdMap,read_ready);
    if(bridge){
        if(!client_enabled(&map->clients) || (reader && !extended)) return -1;
        clients=map->clients;
    }else if(!extended && length!=offsetof(FdMap,tty)) return -1;
    if((map->magic!=FD_MAP && map->magic!=FD_SHELL_MAP) || map->parent!=(ULONG)getppid()) return -1;
    rt_mounts=map->mounts;
    if(validate_mounts()) return -1;
    if(map->magic==FD_SHELL_MAP && remember_shell()) return -1;
    if(map->magic==FD_MAP && !bridge) installed_tool_lookup();
    rt_drop_fds();
    int console_input=0;
    for(int i=0;i<FDS;i++){
        HANDLE h=map->fd[i].h;
        if(!h){
            int kind=map->fd[i].file;
            if(!kind) continue;
            if(kind==MAP_NULL){
                int flags=map->fd[i].access;
                if((flags&~(O_ACCMODE|O_APPEND)) || (flags&O_ACCMODE)==O_ACCMODE) return -1;
                object_kind[i]=RT_NULL;
                access_flags[i]=flags;
                continue;
            }
            if(!extended || kind<2 || kind>1+TTY_RDWR_ERR) return -1;
            terminal[i]=kind-1;
            if(kind==1+NS_INPUT && map->fd[i].access==O_CLOEXEC){
                descriptor_flags[i]=FD_CLOEXEC;
                if(git_tool) git_input=i;
            }
            if(tty_input(terminal[i])) console_input=1;
            access_flags[i]=duplex_tty(terminal[i])?O_RDWR:
                (kind==2 || kind==1+STREAM_IN)?O_RDONLY:O_WRONLY;
            has_tty=1;
            continue;
        }
        if((LONG_PTR)h<=0 || ((ULONG_PTR)h&3)) return -1;
        int fifo=full && map->fd[i].file==RT_FIFO;
        if(fifo){
            int flags=map->fd[i].access;
            if((flags&~(O_ACCMODE|O_NONBLOCK)) || (flags&O_ACCMODE)==O_ACCMODE) return -1;
        }else if((unsigned)map->fd[i].file>1 ||
           (map->fd[i].access&~(O_ACCMODE|O_APPEND|(map->fd[i].file==RT_REGULAR?O_NONBLOCK:0)))) return -1;
        for(int j=0;j<i;j++) if(files[j]==h) return -1;
        struct { BOOLEAN inherit,protect; } attr;
        if(NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)<0 ||
           !attr.inherit || attr.protect || rt_inherit(h,FALSE)) return -1;
        files[i]=h;
        object_kind[i]=map->fd[i].file;
        access_flags[i]=map->fd[i].access;
        if(fifo){
            BYTE key[16];
            struct stat st;
            if(rt_fifo_info(h,access_flags[i],key,&st)) return -1;
            fifos[i]=new_fifo(access_flags[i],key,&st,1);
            if(!fifos[i]) return -1;
        }
    }
    if(full) for(int i=0;i<FDS;i++) for(int j=0;j<3;j++){
        HANDLE h=full->hold[i][j];
        if(!h) continue;
        struct { BOOLEAN inherit,protect; } attr;
        if(!fifos[i] || (LONG_PTR)h<=0 || ((ULONG_PTR)h&3) ||
           NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)<0 ||
           !attr.inherit || attr.protect || NtClose(h)<0) return -1;
    }
    if(reader && (!console_input || rt_use_reader(map->read_ready,TRUE))) return -1;
    if(extended) return has_tty?rt_import_tty(&map->tty):-1;
    return rt_clean_handles();
}

int rt_inherit_fds(BOOLEAN enable)
{
    if(enable && rt_clean_handles()) return -1;
    for(int i=0;i<FDS;++i){
        if(!files[i] || !rt_inherit(files[i],enable)) continue;
        if(!enable) _exit(118);
        for(int j=0;j<i;++j) if(files[j] && rt_inherit(files[j],FALSE)) _exit(118);
        return -1;
    }
    for(int k=0;k<NS_ANCHORS;k++){
        if(!rt_anchors[k] || !rt_inherit(rt_anchors[k],enable)) continue;
        if(!enable) _exit(118);
        for(int j=0;j<k;j++) if(rt_anchors[j] && rt_inherit(rt_anchors[j],FALSE)) _exit(118);
        for(int j=0;j<FDS;j++) if(files[j] && rt_inherit(files[j],FALSE)) _exit(118);
        return -1;
    }
    for(int i=0;i<FDS;i++){
        if(!fifo_inherit(fifos[i],enable)) continue;
        if(!enable) _exit(118);
        for(int j=0;j<i;j++) if(fifo_inherit(fifos[j],FALSE)) _exit(118);
        for(int j=0;j<FDS;j++) if(files[j] && rt_inherit(files[j],FALSE)) _exit(118);
        for(int k=0;k<NS_ANCHORS;k++) if(rt_anchors[k] && rt_inherit(rt_anchors[k],FALSE)) _exit(118);
        return -1;
    }
    if(has_tty) inherit_terminal(rt_tty_port(),rt_read_ready,enable);
    return 0;
}
enum { PIPE_QUOTA=4096 };
static int pipe_pair(int f[2],int duplex,int flags,int minimum)
{
    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa={0};
    HANDLE directory,r,w;
    IO_STATUS_BLOCK io;
    LARGE_INTEGER timeout={.QuadPart=-50000000};
    if(!f) return fail(EFAULT);
    if(flags&~(O_CLOEXEC|O_NONBLOCK)) return fail(EINVAL);
    if(minimum<0 || minimum>=FDS) return fail(EINVAL);
    int a=vacant(minimum),b=vacant(a+1);
    if(b>=FDS) return fail(EMFILE);
    RtlInitUnicodeString(&path,L"\\Device\\NamedPipe\\");
    oa.Length=sizeof(oa);oa.ObjectName=&path;oa.RootDirectory=NULL;
    NTSTATUS s=NtOpenFile(&directory,GENERIC_READ|SYNCHRONIZE,&oa,&io,3,FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) return fail(EIO);
    oa.RootDirectory=directory;
    RtlInitUnicodeString(&path,L"");
    /* The new, unnamed reader needs WRITE_ATTRIBUTES for F_SETFL on its
       own pipe mode. A one-way reader never receives FILE_WRITE_DATA. */
    s=NtCreateNamedPipeFile(&r,GENERIC_READ|(duplex?GENERIC_WRITE:FILE_WRITE_ATTRIBUTES)|SYNCHRONIZE,
        &oa,&io,3,FILE_CREATE,FILE_SYNCHRONOUS_IO_NONALERT,0,0,!!(flags&O_NONBLOCK),1,
        PIPE_QUOTA,PIPE_QUOTA,&timeout);
    NtClose(directory);
    if(s<0) return fail(EIO);
    oa.RootDirectory=r;
    s=NtOpenFile(&w,GENERIC_WRITE|FILE_READ_ATTRIBUTES|(duplex?GENERIC_READ:0)|SYNCHRONIZE,&oa,&io,3,FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) {NtClose(r);return fail(EIO);}
    access_flags[a]=duplex?O_RDWR:O_RDONLY;
    access_flags[b]=duplex?O_RDWR:O_WRONLY;
    files[a]=r;files[b]=w;
    if((flags&O_NONBLOCK) && pipe_flags(b,1,flags)){
        int saved=errno;
        close(a);
        close(b);
        return fail(saved);
    }
    descriptor_flags[a]=descriptor_flags[b]=(flags&O_CLOEXEC)?FD_CLOEXEC:0;
    f[0]=a;f[1]=b;
    return 0;
}
int pipe(int f[2]){return pipe_pair(f,0,0,0);}
int pipe2(int f[2],int flags){return pipe_pair(f,0,flags,0);}
int rt_duplex(int f[2]){return pipe_pair(f,1,0,0);}
int nx_pipe_above(int f[2],int minimum){return pipe_pair(f,0,O_CLOEXEC,minimum);}
static int broken(NTSTATUS s)
{
    return (ULONG)s==0xc000014b || (ULONG)s==0xc00000b0 || (ULONG)s==0xc00000b1;
}

/* Nixspan pipes use synchronous handles. Query the read side without
   consuming data or borrowing a user buffer for a pending read. */
API NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);
API NtDelayExecution(BOOLEAN,PLARGE_INTEGER);

/* MS-FSCC FilePipeLocalInformation, class 24. */
typedef struct {
    ULONG type,config,max_instances,instances,quota,available;
    ULONG out_quota,remaining,state,end;
} PipeInfo;

static NTSTATUS pipe_info(HANDLE h,PipeInfo *info)
{
    IO_STATUS_BLOCK io={0};
    NTSTATUS status=NtQueryInformationFile(h,&io,info,sizeof *info,(FILE_INFORMATION_CLASS)24);
    if(!status && io.Information!=sizeof *info) return (NTSTATUS)0xc0000004;
    return status;
}

/* Adopt only a synchronous, non-inheritable byte pipe endpoint from the
   launcher. The caller retains ownership on failure. */
int rt_receive_pipe(HANDLE h,int flags)
{
    if(flags!=O_RDONLY && flags!=O_WRONLY) return fail(EINVAL);
    ULONG required=flags==O_RDONLY?FILE_READ_DATA:FILE_WRITE_DATA;
    ULONG end=flags==O_RDONLY?1:0;
    if((LONG_PTR)h<=0 || ((ULONG_PTR)h&3)) return fail(EBADF);
    for(int i=0;i<FDS;i++) if(files[i]==h) return fail(EBADF);
    struct { BOOLEAN inherit,protect; } attr;
    if(NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)<0 ||
       attr.inherit || attr.protect) return fail(EACCES);
    IO_STATUS_BLOCK io={0};
    ULONG mode=0,access=0;
    PipeInfo info={0};
    /* CreatePipe can use a duplex pipe with a read-only server handle.
       Validate the actual granted access independently of the pipe configuration. */
    if(NtQueryInformationFile(h,&io,&mode,sizeof mode,(FILE_INFORMATION_CLASS)16) ||
       io.Information!=sizeof mode || !(mode&FILE_SYNCHRONOUS_IO_NONALERT) ||
       NtQueryInformationFile(h,&io,&access,sizeof access,(FILE_INFORMATION_CLASS)8) ||
       io.Information!=sizeof access || (access&(FILE_READ_DATA|FILE_WRITE_DATA))!=required ||
       pipe_info(h,&info) || info.type || (info.config!=0 && info.config!=2) || info.end!=end ||
       (info.state!=3 && info.state!=4)) return fail(EINVAL);
    int fd=vacant(3);
    if(fd>=FDS) return fail(EMFILE);
    files[fd]=h;
    access_flags[fd]=flags;
    descriptor_flags[fd]=FD_CLOEXEC;
    return fd;
}

#include "core/tcp.h"

static int readable(int fd)
{
    if(fd<0) return 0;
    if(!valid(fd)) return POLLNVAL;
    if(fifos[fd]) return fifo_poll(fifos[fd],0);
    if(terminal[fd]==STREAM_IN) return rt_stream_readable();
    if(tty_input(terminal[fd])) return rt_tty_readable();
    if(terminal[fd] || (access_flags[fd]&O_ACCMODE)==O_WRONLY) return fail(ENOSYS);
    if(object_kind[fd]) return POLLIN;
    PipeInfo info={0};
    NTSTATUS status=pipe_info(files[fd],&info);
    if(broken(status)) return POLLHUP;
    if(status) return fail(EIO);
    if(info.state!=3 && info.state!=4) return fail(EIO);
    return (info.available?POLLIN:0) | (info.state==4?POLLHUP:0);
}

static int writable(int fd)
{
    if(!valid(fd)) return POLLNVAL;
    if(fifos[fd]) return fifo_poll(fifos[fd],1);
    if((access_flags[fd]&O_ACCMODE)==O_RDONLY) return POLLERR;
    if(terminal[fd] || object_kind[fd]) return POLLOUT;
    PipeInfo info={0};
    NTSTATUS status=pipe_info(files[fd],&info);
    if(broken(status) || (!status && info.state==4)) return POLLERR;
    if(status || info.state!=3) return fail(EIO);
    return info.remaining?POLLOUT:0;
}

int poll(struct pollfd *set,nfds_t count,int timeout)
{
    if(count>FDS) return fail(EINVAL);
    if(count && !set) return fail(EFAULT);
    LARGE_INTEGER start={0},freq={0};
    if(timeout>0 && (NtQueryPerformanceCounter(&start,&freq) || start.QuadPart<0 ||
       freq.QuadPart<=0 || freq.QuadPart>MAXLONG)) return fail(EIO);
    /* Convert once, rounding up. Both factors fit positive 31-bit integers. */
    LONGLONG ticks=timeout>0?((LONGLONG)timeout*freq.QuadPart+999)/1000:0;
    int backoff=1;
    for(;;){
        LONG observed=InterlockedCompareExchange(&pipe_generation,0,0);
        if(rt_poll_signals()) return -1;
        int ready=0,console=0;
        for(nfds_t i=0;i<count;i++){
            int fd=set[i].fd;
            int result;
            if(tcp_fd(fd)){
                /* The bridge supports ordinary reads and writes. libcurl
                   requests POLLPRI alongside them. Only an exception-only
                   wait would have no supported event to wake it. */
                if(object_kind[fd]!=RT_LOCAL && (set[i].events&POLLPRI) &&
                   !(set[i].events&(POLLIN|POLLOUT))) return fail(ENOTSUP);
                result=tcp_request(fd,5,set[i].events,NULL,0);
            }else{
                result=fd>=0 && !valid(fd)?POLLNVAL:0;
                if(fd>=0 && (set[i].events&POLLIN)){
                    result=readable(fd);
                    if(!result && tty_input(terminal[fd])) console=1;
                }
                if(fd>=0 && result>=0 && (set[i].events&POLLOUT)) result|=writable(fd);
            }
            if(result<0) return -1;
            set[i].revents=(short)result;
            if(result) ++ready;
        }
        if(ready || !timeout) return ready;
        if(timeout<0){
            LARGE_INTEGER delay={.QuadPart=-100000};
            if(poll_delay(observed,delay,console)) return -1;
            continue;
        }
        LARGE_INTEGER now;
        if(NtQueryPerformanceCounter(&now,NULL) || now.QuadPart<start.QuadPart) return fail(EIO);
        LONGLONG elapsed=now.QuadPart-start.QuadPart;
        if(elapsed>=ticks) return 0;
        /* Limit each sleep before converting ticks to relative 100ns units. */
        LONGLONG remaining=ticks-elapsed;
        LONGLONG cap=((LONGLONG)backoff*freq.QuadPart+999)/1000;
        LONGLONG pause=remaining<cap?remaining:cap;
        LARGE_INTEGER interval={.QuadPart=-((pause*10000000+freq.QuadPart-1)/freq.QuadPart)};
        if(poll_delay(observed,interval,console)) return -1;
        if(backoff<16) backoff*=2;
    }
}

/* Synchronous NT I/O changes the file object's current offset even when
   ByteOffset is explicit. Reopen the same object by handle, never by path. */
static ssize_t positioned(int fd,void *buf,size_t count,off_t offset,int writing)
{
    HANDLE original=rt_file(fd),file;
    if(!original) return -1;
    if((access_flags[fd]&O_ACCMODE)==(writing?O_RDONLY:O_WRONLY)) return fail(EBADF);
    if(offset<0) return fail(EINVAL);
    if(!count) return 0;
    if(!buf) return fail(EFAULT);
    ULONG bytes=(ULONG)min(count,MAXLONG);
    if(offset>INT64_MAX-bytes) return fail(EOVERFLOW);
    UNICODE_STRING empty={0};
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.RootDirectory=original,.ObjectName=&empty};
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtOpenFile(&file,SYNCHRONIZE|(writing?FILE_WRITE_DATA:FILE_READ_DATA),
                          &oa,&io,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) return fail((ULONG)s==0xc00000ba?EISDIR:(ULONG)s==0xc0000022?EACCES:EIO);
    LARGE_INTEGER pos={.QuadPart=offset};
    s=writing?NtWriteFile(file,NULL,NULL,NULL,&io,buf,bytes,&pos,NULL):
              NtReadFile(file,NULL,NULL,NULL,&io,buf,bytes,&pos,NULL);
    NtClose(file);
    if(!writing && (ULONG)s==0xc0000011) return 0;
    return s?fail((ULONG)s==0xc000007f?ENOSPC:EIO):(ssize_t)io.Information;
}
ssize_t pread(int f,void *p,size_t n,off_t off){return positioned(f,p,n,off,0);}
ssize_t pwrite(int f,const void *p,size_t n,off_t off){return positioned(f,(void *)p,n,off,1);}

ssize_t read(int f,void *buf,size_t count)
{
    IO_STATUS_BLOCK io;
    if(!valid(f)||(terminal[f] && !tty_input(terminal[f]) && terminal[f]!=STREAM_IN) ||
       (rt_is_null(f) && (access_flags[f]&O_ACCMODE)==O_WRONLY)) return fail(EBADF);
    if(fifos[f]) return fifo_io(fifos[f],(void *)buf,count,0);
    if(!count && !rt_datagram(f)) return 0;
    if(!buf && count) return fail(EFAULT);
    if(rt_is_random(f)) return getrandom(buf,count,0);
    if(tcp_fd(f)) return rt_socket_transfer(f,2,0,buf,count,NULL);
    if(rt_is_null(f)) return 0;
    if(terminal[f]==STREAM_IN) return rt_stream_read(buf,count);
    if(tty_input(terminal[f])) return input?input(buf,count):fail(EBADF);
    /* A synchronous empty pipe read otherwise prevents cooperative
       SIGCHLD delivery. Wait on child handles and recheck the pipe on a
       bounded timeout. Ordinary pipes retain their direct NT read. */
    if(!object_kind[f] && rt_child_watch()){
        int flags=pipe_flags(f,0,0);
        if(flags<0) return -1;
        if(!(flags&O_NONBLOCK)) while(rt_child_watch()){
            int ready=readable(f);
            if(ready<0) return -1;
            if(ready) break;
            int signal=rt_wait_signal(~0u,-1);
            if(signal<0) return -1;
            if(signal) return fail(EINTR);
        }
    }
    /* NPFS charges a pending read against the writer's reported quota.
       Reserving the entire quota makes an empty pipe indistinguishable
       from a full pipe to poll(POLLOUT). Allow one byte of headroom.
       A buffered read can still drain every available byte in one call. */
    if(!object_kind[f] && count>=PIPE_QUOTA){
        PipeInfo info;
        if(!pipe_info(files[f],&info) && !info.available && info.state==3){
            ULONG quota=info.end?info.quota:info.out_quota;
            if(quota>1 && count>=quota) count=quota-1;
        }
    }
    NTSTATUS s=NtReadFile(files[f],NULL,NULL,NULL,&io,buf,(ULONG)min(count,MAXLONG),NULL,NULL);
    if((ULONG)s==0xc00000d9) return fail(EAGAIN); /* STATUS_PIPE_EMPTY */
    if(broken(s)||(ULONG)s==0xc0000011) return 0;
    if(s!=0) return fail((ULONG)s==0xc0000022?EBADF:EIO);
    if(!object_kind[f] && io.Information) pipe_changed();
    return (ssize_t)io.Information;
}
/* The minimal Native library can also be linked without POSIX signals. */
void rt_sigpipe(void);
void rt_no_sigpipe(void){}
#pragma comment(linker,"/alternatename:rt_sigpipe=rt_no_sigpipe")

ssize_t write(int f,const void *buf,size_t count)
{
    IO_STATUS_BLOCK io;
    if(!valid(f) || terminal[f]==1 || terminal[f]==STREAM_IN ||
       (rt_is_null(f) && (access_flags[f]&O_ACCMODE)==O_RDONLY)) return fail(EBADF);
    if(fifos[f]) return fifo_io(fifos[f],(void *)buf,count,1);
    if(!count && !rt_datagram(f)) return 0;
    if(!buf && count) return fail(EFAULT);
    if(rt_is_random(f)) return fail(EBADF);
    if(tcp_fd(f)) return rt_socket_transfer(f,3,0,(void *)buf,count,NULL);
    if(rt_is_null(f)) return (ssize_t)min(count,MAXLONG);
    if(terminal[f]==STREAM_OUT || terminal[f]==STREAM_ERR) return rt_stream_write(terminal[f]-STREAM_IN,buf,count);
    if(terminal[f]) return output?output(tty_output(terminal[f])-1,buf,count):fail(EBADF);
    NTSTATUS s=NtWriteFile(files[f],NULL,NULL,NULL,&io,(PVOID)buf,(ULONG)min(count,MAXLONG),NULL,NULL);
    /* A nonblocking byte pipe may complete an oversized write with zero
       bytes even when POLLOUT is set. Retry only when no bytes were sent.
       Keep small writes atomic and let the caller handle any short count.
       Another writer can consume the quota, so never loop here. */
    if(!object_kind[f] && count>NX_PIPE_ATOMIC &&
       ((!s && !io.Information) || (ULONG)s==0xc00000ae)){
        PipeInfo info={0};
        if(!pipe_info(files[f],&info) && info.state==3 && !info.type &&
           info.remaining && info.remaining<count && info.remaining<=MAXLONG)
            s=NtWriteFile(files[f],NULL,NULL,NULL,&io,(PVOID)buf,info.remaining,NULL,NULL);
    }
    if(broken(s)){
        if(rt_pipe_handle(f) && !rt_is_socketpair(f)) rt_sigpipe();
        return fail(EPIPE);
    }
    if((ULONG)s==0xc00000ae || (!s && !io.Information && !object_kind[f])) return fail(EAGAIN);
    if(s!=0) return fail((ULONG)s==0xc0000022?EBADF:EIO);
    if(!object_kind[f] && io.Information) pipe_changed();
    return (ssize_t)io.Information;
}
