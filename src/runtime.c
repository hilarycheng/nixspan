#include "terminal.h"
#include "nt-process.h"
#include "posix.h"
#define SELF ((HANDLE)(LONG_PTR)-1)
#define API NTSYSAPI NTSTATUS NTAPI
API RtlCloneUserProcess(ULONG,PVOID,PVOID,HANDLE,NshProcessInfo *);
API RtlQueryEnvironmentVariable_U(PVOID,PUNICODE_STRING,PUNICODE_STRING);
API NtResumeThread(HANDLE,PULONG);
API NtCreateNamedPipeFile(PHANDLE,ULONG,POBJECT_ATTRIBUTES,PIO_STATUS_BLOCK,ULONG,ULONG,
                          ULONG,ULONG,ULONG,ULONG,ULONG,ULONG,ULONG,PLARGE_INTEGER);
API NtSetInformationObject(HANDLE,ULONG,PVOID,ULONG);
API NtOpenSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
API NtSetEvent(HANDLE,PLONG);
API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);
typedef struct { LONG code; PVOID peb; ULONG_PTR mask; LONG priority; ULONG_PTR id,ppid; } Id;
static Id who(HANDLE h)
{
    static Id x;
    if(NtQueryInformationProcess(h,ProcessBasicInformation,&x,sizeof(x),NULL)<0) _exit(110);
    return x;
}
Terminal *term;
int nsh_errno;
static int fail(int e){errno=e;return -1;}
pid_t getpid(void){return (pid_t)who(SELF).id;}
pid_t getppid(void){return (pid_t)who(SELF).ppid;}
_Noreturn void _exit(int rc){RtlExitUserProcess(rc&255);}
enum { FDS=32,KIDS=8 };
static HANDLE files[FDS];
static int closed[3];
static DWORD cursor;
static struct {pid_t id; HANDLE h;} children[KIDS];
static int valid(int f){return f>=0 && f<FDS && (f<3?!closed[f]:files[f]!=NULL);}
void reset_input(void){cursor=0;}
int close(int f)
{
    if(!valid(f)) return fail(EBADF);
    if(f<3) closed[f]=1;
    else {
        if(NtClose(files[f])<0) return fail(EIO);
        files[f]=NULL;
    }
    return 0;
}
static int inherit(HANDLE h,BOOLEAN yes)
{
    static struct { BOOLEAN inherit,protect; } attr;
    attr.inherit=yes;
    return NtSetInformationObject(h,4,&attr,sizeof(attr))<0;
}
int pipe(int f[2])
{
    static UNICODE_STRING path;
    static OBJECT_ATTRIBUTES oa;
    static HANDLE directory,r,w;
    static IO_STATUS_BLOCK io;
    static LARGE_INTEGER timeout={.QuadPart=-50000000};
    if(!f) return fail(EFAULT);
    int a=3;
    while(a<FDS && files[a]) ++a;
    int b=a+1;
    while(b<FDS && files[b]) ++b;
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
    files[a]=r;files[b]=w;f[0]=a;f[1]=b;
    return 0;
}
static int broken(NTSTATUS s)
{
    return (ULONG)s==0xc000014b || (ULONG)s==0xc00000b0 || (ULONG)s==0xc00000b1;
}
ssize_t read(int f,void *buf,size_t count)
{
    static IO_STATUS_BLOCK io;
    if(!valid(f)||f==1||f==2) return fail(EBADF);
    if(!count) return 0;
    if(!buf) return fail(EFAULT);
    if(f==0){
        size_t n=term->len;
        if(n>=LINE || cursor>=n) return 0;
        n=min(n-cursor,count);
        for(size_t i=0;i<n;++i) ((volatile char *)buf)[i]=term->line[cursor++];
        return (ssize_t)n;
    }
    NTSTATUS s=NtReadFile(files[f],NULL,NULL,NULL,&io,buf,(ULONG)min(count,MAXLONG),NULL,NULL);
    if(broken(s)||(ULONG)s==0xc0000011) return 0;
    if(s!=0) return fail((ULONG)s==0xc0000022?EBADF:EIO);
    return (ssize_t)io.Information;
}
ssize_t write(int f,const void *buf,size_t count)
{
    static IO_STATUS_BLOCK io;
    if(!valid(f)||f==0) return fail(EBADF);
    if(!count) return 0;
    if(!buf) return fail(EFAULT);
    if(f<3){
        DWORD used=term->used[f-1];
        if(used>=CAP || count>=CAP-used) return fail(EIO);
        for(size_t i=0;i<count;++i) term->out[f-1][used+i]=((volatile const char *)buf)[i];
        term->used[f-1]=used+(DWORD)count;
        return (ssize_t)count;
    }
    NTSTATUS s=NtWriteFile(files[f],NULL,NULL,NULL,&io,(PVOID)buf,(ULONG)min(count,MAXLONG),NULL,NULL);
    if(broken(s)) return fail(EPIPE);
    if(s!=0) return fail((ULONG)s==0xc0000022?EBADF:EIO);
    return (ssize_t)io.Information;
}
static int vacancy(void)
{
    for(int j=0;j<KIDS;++j) if(!children[j].h) return j;
    return fail(EAGAIN);
}
static pid_t record(int slot,NshProcessInfo *v)
{
    Id x=who(v->process);
    if(!v->pid || x.id!=(ULONG_PTR)v->pid || x.ppid!=(ULONG_PTR)getpid() ||
       x.id>MAXLONG || !v->thread) _exit(115);
    children[slot].id=(pid_t)x.id;
    children[slot].h=v->process;
    return (pid_t)x.id;
}
pid_t fork(void)
{
    static NshProcessInfo v;
    int slot=vacancy();
    if(slot<0) return -1;
    int owner=getpid();
    int i;
    for(i=3;i<FDS;++i) if(files[i] && inherit(files[i],TRUE)) break;
    v.length=sizeof(v);
    NTSTATUS s=i==FDS?RtlCloneUserProcess(2,NULL,NULL,NULL,&v):-1;
    for(int j=3;j<i;++j) if(files[j] && inherit(files[j],FALSE)) _exit(118);
    if(s==0x129){
        if(getpid()==owner || getppid()!=owner) _exit(119);
        for(int j=0;j<KIDS;++j) children[j].h=NULL;
        return 0;
    }
    if(s) return fail(EAGAIN);
    pid_t id=record(slot,&v);
    NtClose(v.thread);
    return id;
}
API NtWaitForMultipleObjects(ULONG,HANDLE *,ULONG,BOOLEAN,PLARGE_INTEGER);
pid_t waitpid(pid_t pid,int *status,int options)
{
    static HANDLE waits[KIDS];
    static int slots[KIDS];
    static LARGE_INTEGER now;
    if((pid<=0 && pid!=-1) || (options & ~WNOHANG)) return fail(EINVAL);
    int n=0;
    for(int i=0;i<KIDS;++i) if(children[i].h && (pid==-1 || children[i].id==pid)){
        waits[n]=children[i].h;slots[n++]=i;
    }
    if(!n) return fail(ECHILD);
    NTSTATUS r=NtWaitForMultipleObjects((ULONG)n,waits,1,FALSE,options?&now:NULL);
    if(r==0x102 && options) return 0;
    if(r<0 || r>=n) return fail(EIO);
    int j=slots[r];
    Id x=who(children[j].h);
    if(x.id!=(ULONG_PTR)children[j].id || x.ppid!=(ULONG_PTR)getpid()) _exit(114);
    NtClose(children[j].h);children[j].h=NULL;
    if(status) *status=(ULONG)x.code<=255?x.code<<8:0xffff;
    return children[j].id;
}
int start_image(int which,int endpoint)
{
    int slot=vacancy();
    if(slot<0) return -1;
    if(endpoint!=-1 && (endpoint<3 || !valid(endpoint))) return fail(EBADF);
    HANDLE h=endpoint<0?NULL:files[endpoint];
    static WCHAR path[MAX_PATH],arg[17];
    static UNICODE_STRING file,dos,line;
    static PRTL_USER_PROCESS_PARAMETERS params;
    static NshProcessInfo v;
    static ULONG old;
    UNICODE_STRING src=NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters->ImagePathName;
    unsigned n=src.Length/2;
    while(n && src.Buffer[n-1]!=L'\\') --n;
    if(!n || n>=MAX_PATH-20 || (unsigned)which>RECV) return fail(EIO);
    for(unsigned j=0;j<n;++j) path[j]=((volatile WCHAR *)src.Buffer)[j];
    const char *s=names[which]+2;
    while(*s && n<MAX_PATH-1) path[n++]=(WCHAR)*s++;
    if(n>=MAX_PATH) return fail(EIO);
    path[n]=0;
    RtlInitUnicodeString(&dos,path);
    for(unsigned j=0;j<16;++j) arg[j]=L"0123456789abcdef"[((ULONG_PTR)h>>(60-j*4))&15];
    RtlInitUnicodeString(&line,arg);
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&file,NULL,NULL)<0) return fail(EIO);
    NTSTATUS st=RtlCreateProcessParametersEx(&params,&dos,NULL,NULL,&line,NULL,NULL,NULL,NULL,NULL,1);
    if(st>=0){
        v.length=sizeof(v);
        if(h && inherit(h,TRUE)) _exit(117);
        st=RtlCreateUserProcess(&file,0,params,NULL,NULL,NULL,h!=NULL,NULL,NULL,&v);
        if(h && inherit(h,FALSE)) _exit(118);
        RtlDestroyProcessParameters(params);
    }
    RtlFreeUnicodeString(&file);
    if(st<0) return fail(EIO);
    pid_t id=record(slot,&v);
    static struct {
        NTSTATUS code;
        PVOID teb;
        HANDLE pid,tid;
        ULONG_PTR affinity;
        LONG priority,base;
    } first;
    if(NtQueryInformationThread(v.thread,(THREADINFOCLASS)0,&first,sizeof(first),NULL)<0 ||
       first.pid!=v.pid || first.tid!=v.tid) _exit(115);
    if(NtResumeThread(v.thread,&old)!=0 || old!=1) _exit(116);
    NtClose(v.thread);
    return id;
}

void NTAPI entry(void *arg)
{
    (void)arg;
    static WCHAR w[180];
    static UNICODE_STRING key,val;
    static HANDLE section;
    static SIZE_T size;
    static OBJECT_ATTRIBUTES oa;
    RtlInitUnicodeString(&key,L"NSH_SESSION");
    val.Buffer=w;val.MaximumLength=sizeof(w);
    if(RtlQueryEnvironmentVariable_U(NULL,&key,&val)<0) _exit(121);
    oa.Length=sizeof(oa);oa.Attributes=OBJ_CASE_INSENSITIVE;oa.ObjectName=&val;
    if(NtOpenSection(&section,SECTION_MAP_READ|SECTION_MAP_WRITE,&oa)<0) _exit(122);
    if(NtMapViewOfSection(section,SELF,(PVOID *)&term,0,0,NULL,&size,1,0,PAGE_READWRITE)<0 ||
       size<sizeof(Terminal)) _exit(123);
    NtClose(section);
    if(term->signature!=SIGNATURE || term->owner!=(DWORD)getppid() ||
       term->worker!=(DWORD)getpid()) _exit(124);
    HANDLE request=term->request,reply=term->reply;
    if(NtSetEvent(reply,NULL)<0) _exit(125);
    for(;;){
        if(NtWaitForSingleObject(request,FALSE,NULL)!=0 || term->len>=LINE) _exit(126);
        reset_input();
        serve();
        int done=term->exit_now, status=term->status;
        if(NtSetEvent(reply,NULL)<0) _exit(125);
        if(done) _exit(status);
    }
}
#include <intrin.h>
__declspec(noreturn) void __cdecl __report_rangecheckfailure(void)
{
    __fastfail(FAST_FAIL_RANGE_CHECK_FAILURE);
}
