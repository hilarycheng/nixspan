#include "internal.h"
#include <stdarg.h>
#include <fcntl.h>
#include <poll.h>
API NtCreateNamedPipeFile(PHANDLE,ULONG,POBJECT_ATTRIBUTES,PIO_STATUS_BLOCK,ULONG,ULONG,
                          ULONG,ULONG,ULONG,ULONG,ULONG,ULONG,ULONG,PLARGE_INTEGER);
API NtSetInformationObject(HANDLE,ULONG,PVOID,ULONG);
API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
HANDLE rt_root;
enum { FDS=32 };
static HANDLE files[FDS];
static int regular[FDS];
static int access_flags[FDS]={O_RDONLY,O_WRONLY,O_WRONLY};
static int descriptor_flags[FDS];
static int terminal[FDS]={1,2,3};
API NtDuplicateObject(HANDLE,HANDLE,HANDLE,PHANDLE,ACCESS_MASK,ULONG,ULONG);
#define SELF ((HANDLE)(LONG_PTR)-1)
static rt_input_fn input;
static rt_output_fn output;
static int has_tty;

void rt_set_io(rt_input_fn in,rt_output_fn out)
{
    input=in;
    output=out;
}
static int valid(int f){return f>=0 && f<FDS && (terminal[f] || files[f]!=NULL);}
int isatty(int f)
{
    if(!valid(f)){errno=EBADF;return 0;}
    if(!has_tty || !terminal[f]){errno=ENOTTY;return 0;}
    return 1;
}
int close(int f)
{
    if(!valid(f)) return fail(EBADF);
    if(files[f] && NtClose(files[f])<0) return fail(EIO);
    files[f]=NULL;
    access_flags[f]=descriptor_flags[f]=0;
    terminal[f]=regular[f]=0;
    return 0;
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
    terminal[to]=terminal[fd];
    regular[to]=regular[fd];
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

int fcntl(int fd,int cmd,...)
{
    if(!valid(fd)) return fail(EBADF);
    if(cmd==F_GETFD) return descriptor_flags[fd];
    if(cmd==F_GETFL) return access_flags[fd];
    if(cmd!=F_SETFD && cmd!=F_DUPFD && cmd!=F_DUPFD_CLOEXEC) return fail(EINVAL);
    va_list args;
    va_start(args,cmd);
    int arg=va_arg(args,int);
    va_end(args);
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
    return valid(fd) && !regular[fd]?files[fd]:NULL;
}

int rt_available(void)
{
    return vacant(0)<FDS;
}

int rt_attach(HANDLE h,int flags)
{
    int i=vacant(0);
    if(i<FDS){
        regular[i]=1;
        access_flags[i]=flags&(O_ACCMODE|O_APPEND);
        descriptor_flags[i]=flags&O_CLOEXEC?FD_CLOEXEC:0;
        files[i]=h;
        return i;
    }
    NtClose(h);
    return fail(EMFILE);
}

HANDLE rt_file(int fd)
{
    if(!valid(fd) || !regular[fd]){
        errno=valid(fd)?ESPIPE:EBADF;
        return NULL;
    }
    return files[fd];
}


typedef struct {
    ULONG magic,parent;
    struct { HANDLE h; int access,file; } fd[FDS];
    /* Optional suffix. Ordinary pipe and file maps keep their original ABI. */
    TtyPort tty;
} FdMap;

static FdMap transfer;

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

void rt_end_transfer(void)
{
    if(transfer.tty.magic){
        rt_tty_inherit(&transfer.tty,FALSE);
        transfer.tty.magic=0;
    }
    for(int i=0;i<FDS;i++){
        HANDLE h=transfer.fd[i].h;
        if(h && rt_inherit(h,FALSE)) _exit(118);
        transfer.fd[i].h=NULL;
        transfer.fd[i].file=0;
    }
}

int rt_begin_transfer(UNICODE_STRING *data)
{
    transfer.magic=0x3544464e;
    transfer.parent=(ULONG)getpid();
    if(rt_clean_handles()) return -1;
    int any=0,tty=0;
    for(int i=0;i<FDS;i++){
        if(descriptor_flags[i]&FD_CLOEXEC) continue;
        if(has_tty && terminal[i]){
            transfer.fd[i].file=1+terminal[i];
            tty=1;
            continue;
        }
        if(!files[i]) continue;
        if(rt_inherit(files[i],TRUE)){
            rt_end_transfer();
            return fail(EIO);
        }
        transfer.fd[i].h=files[i];
        transfer.fd[i].access=access_flags[i];
        transfer.fd[i].file=regular[i];
        any=1;
    }
    if(tty){
        transfer.tty=*rt_tty_port();
        transfer.tty.parent=transfer.parent;
        rt_tty_inherit(&transfer.tty,TRUE);
        any=1;
    }
    data->Buffer=(PWSTR)&transfer;
    data->MaximumLength=data->Length=tty?sizeof transfer:offsetof(FdMap,tty);
    return any;
}

void rt_drop_fds(void)
{
    for(int i=0;i<FDS;i++) if(valid(i) && close(i)) _exit(118);
}

int rt_import_fds(void)
{
    typedef struct { BYTE prefix[0xe0]; UNICODE_STRING data; } Params;
    Params *p=(Params *)NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters;
    if(!p->data.Length) return 0;
    if(!p->data.Buffer || p->data.Length>p->data.MaximumLength) return -1;
    if(p->data.Length==sizeof(TtyPort)){
        if(rt_import_tty((const TtyPort *)p->data.Buffer)) return -1;
        has_tty=1;
        return 0;
    }
    int extended=p->data.Length==sizeof(FdMap);
    if(!extended && p->data.Length!=offsetof(FdMap,tty)) return -1;
    FdMap *map=(FdMap *)p->data.Buffer;
    if(map->magic!=0x3544464e || map->parent!=(ULONG)getppid()) return -1;
    rt_drop_fds();
    for(int i=0;i<FDS;i++){
        HANDLE h=map->fd[i].h;
        if(!h){
            int kind=map->fd[i].file;
            if(!kind) continue;
            if(!extended || kind<2 || kind>4) return -1;
            terminal[i]=kind-1;
            access_flags[i]=kind==2?O_RDONLY:O_WRONLY;
            has_tty=1;
            continue;
        }
        if((LONG_PTR)h<=0 || ((ULONG_PTR)h&3) || (unsigned)map->fd[i].file>1 ||
           (map->fd[i].access&~(O_ACCMODE|O_APPEND))) return -1;
        for(int j=0;j<i;j++) if(files[j]==h) return -1;
        struct { BOOLEAN inherit,protect; } attr;
        if(NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)<0 ||
           !attr.inherit || attr.protect || rt_inherit(h,FALSE)) return -1;
        files[i]=h;
        regular[i]=map->fd[i].file;
        access_flags[i]=map->fd[i].access;
    }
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
    if(rt_root && rt_inherit(rt_root,enable)){
        if(!enable) _exit(118);
        for(int j=0;j<FDS;j++) if(files[j] && rt_inherit(files[j],FALSE)) _exit(118);
        return -1;
    }
    if(has_tty) rt_tty_inherit(rt_tty_port(),enable);
    return 0;
}
int pipe(int f[2])
{
    static UNICODE_STRING path;
    static OBJECT_ATTRIBUTES oa;
    static HANDLE directory,r,w;
    static IO_STATUS_BLOCK io;
    static LARGE_INTEGER timeout={.QuadPart=-50000000};
    if(!f) return fail(EFAULT);
    int a=vacant(0),b=vacant(a+1);
    if(b>=FDS) return fail(EMFILE);
    RtlInitUnicodeString(&path,L"\\Device\\NamedPipe\\");
    oa.Length=sizeof(oa);oa.ObjectName=&path;oa.RootDirectory=NULL;
    NTSTATUS s=NtOpenFile(&directory,GENERIC_READ|SYNCHRONIZE,&oa,&io,3,FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) return fail(EIO);
    oa.RootDirectory=directory;
    RtlInitUnicodeString(&path,L"");
    s=NtCreateNamedPipeFile(&r,GENERIC_READ|SYNCHRONIZE,&oa,&io,3,FILE_CREATE,
        FILE_SYNCHRONOUS_IO_NONALERT,0,0,0,1,4096,4096,&timeout);
    NtClose(directory);
    if(s<0) return fail(EIO);
    oa.RootDirectory=r;
    s=NtOpenFile(&w,GENERIC_WRITE|SYNCHRONIZE,&oa,&io,3,FILE_SYNCHRONOUS_IO_NONALERT);
    if(s<0) {NtClose(r);return fail(EIO);}
    access_flags[a]=O_RDONLY;
    access_flags[b]=O_WRONLY;
    files[a]=r;files[b]=w;f[0]=a;f[1]=b;
    return 0;
}
static int broken(NTSTATUS s)
{
    return (ULONG)s==0xc000014b || (ULONG)s==0xc00000b0 || (ULONG)s==0xc00000b1;
}

/* Nixspan pipes use synchronous handles. Query the read side without
   consuming data or borrowing a user buffer for a pending read. */
API NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);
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

static int readable(int fd)
{
    if(fd<0) return 0;
    if(!valid(fd)) return POLLNVAL;
    if(terminal[fd]==1) return rt_tty_readable();
    if(terminal[fd] || (access_flags[fd]&O_ACCMODE)==O_WRONLY) return fail(ENOSYS);
    if(regular[fd]) return POLLIN;
    PipeInfo info={0};
    NTSTATUS status=pipe_info(files[fd],&info);
    if(broken(status)) return POLLHUP;
    if(status) return fail(EIO);
    if(info.state!=3 && info.state!=4) return fail(EIO);
    return (info.available?POLLIN:0) | (info.state==4?POLLHUP:0);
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
        int ready=0;
        for(nfds_t i=0;i<count;i++){
            int fd=set[i].fd;
            if(fd>=0 && set[i].events!=POLLIN) return fail(ENOSYS);
            int result=readable(fd);
            if(result<0) return -1;
            set[i].revents=(short)result;
            if(result) ++ready;
        }
        if(ready || !timeout) return ready;
        if(timeout<0) return fail(ENOSYS);
        LARGE_INTEGER now;
        if(NtQueryPerformanceCounter(&now,NULL) || now.QuadPart<start.QuadPart) return fail(EIO);
        LONGLONG elapsed=now.QuadPart-start.QuadPart;
        if(elapsed>=ticks) return 0;
        /* Limit each sleep before converting ticks to relative 100ns units. */
        LONGLONG remaining=ticks-elapsed;
        LONGLONG cap=((LONGLONG)backoff*freq.QuadPart+999)/1000;
        LONGLONG pause=remaining<cap?remaining:cap;
        LARGE_INTEGER interval={.QuadPart=-((pause*10000000+freq.QuadPart-1)/freq.QuadPart)};
        if(NtDelayExecution(FALSE,&interval)) return fail(EIO);
        if(backoff<16) backoff*=2;
    }
}

ssize_t read(int f,void *buf,size_t count)
{
    static IO_STATUS_BLOCK io;
    if(!valid(f)||terminal[f]>1) return fail(EBADF);
    if(!count) return 0;
    if(!buf) return fail(EFAULT);
    if(terminal[f]==1) return input?input(buf,count):fail(EBADF);
    NTSTATUS s=NtReadFile(files[f],NULL,NULL,NULL,&io,buf,(ULONG)min(count,MAXLONG),NULL,NULL);
    if(broken(s)||(ULONG)s==0xc0000011) return 0;
    if(s!=0) return fail((ULONG)s==0xc0000022?EBADF:EIO);
    return (ssize_t)io.Information;
}
ssize_t write(int f,const void *buf,size_t count)
{
    static IO_STATUS_BLOCK io;
    if(!valid(f)||terminal[f]==1) return fail(EBADF);
    if(!count) return 0;
    if(!buf) return fail(EFAULT);
    if(terminal[f]) return output?output(terminal[f]-1,buf,count):fail(EBADF);
    NTSTATUS s=NtWriteFile(files[f],NULL,NULL,NULL,&io,(PVOID)buf,(ULONG)min(count,MAXLONG),NULL,NULL);
    if(broken(s)) return fail(EPIPE);
    if(s!=0) return fail((ULONG)s==0xc0000022?EBADF:EIO);
    return (ssize_t)io.Information;
}
