#include "internal.h"
#ifdef RENEW_PROFILE
#include "phases.h"
#define MARK(point) phase_mark(point)
#else
#define MARK(point) ((void)0)
#endif
#define SELF ((HANDLE)(LONG_PTR)-1)
API RtlCloneUserProcess(ULONG,PVOID,PVOID,HANDLE,NativeProcessInfo *);
__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);
typedef struct { LONG code; PVOID peb; ULONG_PTR mask; LONG priority; ULONG_PTR id,ppid; } Id;
static Id who(HANDLE h)
{
    static Id x;
    if(NtQueryInformationProcess(h,ProcessBasicInformation,&x,sizeof(x),NULL)<0) _exit(110);
    return x;
}

int *__cdecl _errno(void)
{
    static int value;
    return &value;
}

pid_t getpid(void){return (pid_t)who(SELF).id;}
pid_t getppid(void){return (pid_t)who(SELF).ppid;}
_Noreturn void _exit(int rc){RtlExitUserProcess(rc&255);}
enum { KIDS=8 };
static struct {pid_t id; HANDLE h;} children[KIDS];
API NtTerminateProcess(HANDLE,NTSTATUS);
int rt_stop_child(pid_t id,int signal_number)
{
    if(id<=0 || (signal_number!=0 && signal_number!=9 && signal_number!=15)) return fail(EINVAL);
    for(int i=0;i<KIDS;i++){
        if(!children[i].h || children[i].id!=id) continue;
        /* Use the original process handle, never reopen a PID supplied by the shell. */
        HANDLE h=children[i].h;
        Id x=who(h);
        if(x.id!=(ULONG_PTR)id || x.ppid!=(ULONG_PTR)getpid()) return fail(ECHILD);
        LARGE_INTEGER zero={0};
        if(NtWaitForSingleObject(h,FALSE,&zero)!=0x102) return fail(ECHILD);
        if(signal_number && NtTerminateProcess(h,128+signal_number)<0) return fail(EACCES);
        return 0;
    }
    return fail(ECHILD);
}
int rt_vacancy(void)
{
    for(int j=0;j<KIDS;++j) if(!children[j].h) return j;
    return fail(EAGAIN);
}
pid_t rt_record(int slot,NativeProcessInfo *v)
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
    static NativeProcessInfo v;
    int slot=rt_vacancy();
    if(slot<0) return -1;
    int owner=getpid();
    if(rt_inherit_fds(TRUE)) return fail(EAGAIN);
    v.length=sizeof(v);
    ULONG flags=2;
#ifdef RENEW_PROFILE
    if(phase_suspended()) flags|=1;
#endif
    MARK(CLONE_BEGIN);
    NTSTATUS s=RtlCloneUserProcess(flags,NULL,NULL,NULL,&v);
    MARK(s==0x129?CHILD_RETURN:CLONE_RETURN);
    if(rt_inherit_fds(FALSE)) _exit(118);
    if(s==0x129){
        if(getpid()==owner || getppid()!=owner) _exit(119);
        for(int j=0;j<KIDS;++j) children[j].h=NULL;
        rt_tty_fork(owner,getpid());
        return 0;
    }
    if(s) return fail(EAGAIN);
    pid_t id=rt_record(slot,&v);
    rt_tty_fork(owner,id);
    MARK(CHILD_RECORDED);
#ifdef RENEW_PROFILE
    if(phase_suspended()) phase_resume(&v);
#endif
    NtClose(v.thread);
    MARK(THREAD_CLOSED);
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
    MARK(WAIT_BEGIN);
    NTSTATUS r=NtWaitForMultipleObjects((ULONG)n,waits,1,FALSE,options?&now:NULL);
    MARK(WAIT_RETURN);
    if(r==0x102 && options) return 0;
    if(r<0 || r>=n) return fail(EIO);
    int j=slots[r];
    Id x=who(children[j].h);
    if(x.id!=(ULONG_PTR)children[j].id || x.ppid!=(ULONG_PTR)getpid()) _exit(114);
    MARK(EXIT_VERIFIED);
    rt_tty_reap(children[j].id);
    NtClose(children[j].h);children[j].h=NULL;
    MARK(PROCESS_CLOSED);
    if(status) *status=(ULONG)x.code<=255?x.code<<8:0xffff;
    return children[j].id;
}
