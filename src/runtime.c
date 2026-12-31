#include "internal.h"
#include "core/tool.h"
#include "core/zone-history.h"
#include "core/notice.h"
#ifdef RENEW_PROFILE
#include "phases.h"
#define MARK(point) phase_mark(point)
#else
#define MARK(point) ((void)0)
#endif
#define SELF ((HANDLE)(LONG_PTR)-1)
/* Only a program linking times() needs a second query on each reap. */
void rt_child_times(HANDLE);
void rt_ignore_times(HANDLE h){(void)h;}
#pragma comment(linker,"/alternatename:rt_child_times=rt_ignore_times")
API RtlCloneUserProcess(ULONG,PVOID,PVOID,HANDLE,NativeProcessInfo *);
__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);
typedef struct { LONG code; PVOID peb; ULONG_PTR mask; LONG priority; ULONG_PTR id,ppid; } Id;
static Id who(HANDLE h)
{
    Id x;
    if(NtQueryInformationProcess(h,ProcessBasicInformation,&x,sizeof(x),NULL)<0) _exit(110);
    return x;
}

int *__cdecl _errno(void)
{
    static int value;
    extern int *rt_thread_errno(void);
    int *local=rt_thread_errno();
    return local?local:&value;
}

/* Rust's generic Unix errno accessor uses the calling thread's C slot. */
int *errno_location(void){return _errno();}

pid_t getpid(void){return (pid_t)who(SELF).id;}
static ULONG tool_id,tool_parent;
void rt_set_parent(ULONG id,ULONG parent){tool_id=id;tool_parent=parent;}
pid_t getppid(void)
{
    Id current=who(SELF);
    return (pid_t)(tool_id && current.id==tool_id?tool_parent:current.ppid);
}
#ifdef NX_LIFE_TRACE
#include "lifecycle/child.h"
#endif
_Noreturn void _exit(int rc)
{
#ifdef NX_LIFE_TRACE
    life_finish();
#endif
    RtlExitUserProcess(rc&255);
}
enum { KIDS=8 };
/* Only the job-aware fork needs the stop/resume handshake. Registered
   user signals have a separate, one-way event per direct clone. */
typedef struct {HANDLE stop,resume,owner,foreground,notice[2];} Control;
static Control parent_control;
unsigned rt_pending_signals;
int rt_native_waiter;
static unsigned watched;
static int (*receive_notice)(unsigned);
static struct {
    pid_t id,group;
    HANDLE h,stage,loan;
    ULONG server;
    Control control;
    int stopped,continued,cloned;
    unsigned notified;
} children[KIDS];
API NtWaitForMultipleObjects(ULONG,HANDLE *,ULONG,BOOLEAN,PLARGE_INTEGER);
API NtDuplicateObject(HANDLE,HANDLE,HANDLE,PHANDLE,ACCESS_MASK,ULONG,ULONG);
API NtCreateEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,ULONG,BOOLEAN);
API NtSetEvent(HANDLE,PLONG);
API NtCreateJobObject(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
API NtAssignProcessToJobObject(HANDLE,HANDLE);
API NtTerminateJobObject(HANDLE,NTSTATUS);
API NtResumeThread(HANDLE,PULONG);
#define INTERRUPTED_STATUS ((NTSTATUS)0xc000013a) /* STATUS_CONTROL_C_EXIT */
#define KILLED_STATUS ((NTSTATUS)0x40000009) /* Nixspan SIGKILL */
/* Only Native waitpid consumers understand tagged termination. Console
   launchers still expect the conventional eight-bit shell exit code. */
#define SIGNAL_STATUS 0x4e580000u
_Noreturn void rt_exit_signal(int n)
{
    if(!rt_native_waiter) _exit(128+n);
    RtlExitUserProcess((NTSTATUS)(SIGNAL_STATUS+(unsigned)n));
}
static void drop_control(Control *c)
{
    if(c->stop) NtClose(c->stop);
    if(c->resume) NtClose(c->resume);
    if(c->owner) NtClose(c->owner);
    if(c->foreground) NtClose(c->foreground);
    for(int i=0;i<2;i++) if(c->notice[i]) NtClose(c->notice[i]);
    *c=(Control){0};
}

void rt_drop_control(void){drop_control(&parent_control);}

/* The platform library does not depend on the SDK's signal handlers. Only
   programs registering a handler before fork pay for its notification. */
void rt_watch_signals(unsigned mask,int (*receive)(unsigned))
{
    watched=mask;
    receive_notice=receive;
}

static int create_notices(Control *control,HANDLE receivers[2])
{
    for(int i=0;i<2;i++){
        if(!(watched & (1u<<i))) continue;
        HANDLE sender;
        if(NtCreateEvent(&sender,EVENT_MODIFY_STATE|SYNCHRONIZE,NULL,1,FALSE)<0) return -1;
        control->notice[i]=sender;
        if(NtDuplicateObject(SELF,sender,SELF,&receivers[i],SYNCHRONIZE,OBJ_INHERIT,0)<0) return -1;
    }
    return 0;
}

/* The outer shell owns its interrupt event. Only a nested job controller
   needs a bounded wait to observe Ctrl+C through the terminal mailbox.
   Poll and WNOHANG never sleep. Noninteractive waits have no extra wakeups. */
static NTSTATUS wait_children(HANDLE *handles,int n,int block)
{
    LARGE_INTEGER interval={.QuadPart=block<0?-10000:block?-320000:0};
    PLARGE_INTEGER timeout=block>0 && !rt_nested_controller?NULL:&interval;
    for(;;){
        NTSTATUS r=NtWaitForMultipleObjects((ULONG)n,handles,1,FALSE,timeout);
        if(r!=0x102 || block<=0 || !rt_nested_controller) return r;
        if(rt_tty_interrupt()<0) return -1;
    }
}

/* Observe a child without reaping it. The handler may call waitpid and
   change this table, so never use a slot after dispatching the notice. */
int rt_wait_signal(unsigned allow,int block)
{
    HANDLE handles[KIDS*2+3];
    unsigned sources[KIDS*2+3];
    int indices[KIDS*2+3];
    unsigned mask=watched&allow;
    int n=0;
    if(block && rt_interrupt_event) handles[n++]=rt_interrupt_event;
    int first=n;
    for(int i=0;i<2;i++){
        if(!(mask&(1u<<i)) || !parent_control.notice[i]) continue;
        handles[n]=parent_control.notice[i];
        sources[n++]=1u<<i;
    }
    if(mask&RT_CHILD) for(int i=0;i<KIDS;i++){
        if(!children[i].h || children[i].notified==RT_CHILD) continue;
        handles[n]=children[i].h;
        indices[n]=i;
        sources[n++]=RT_CHILD;
        if((mask&RT_CHILD_STOP) && children[i].control.stop &&
           !children[i].stopped && !children[i].notified){
            handles[n]=children[i].control.stop;
            indices[n]=i;
            sources[n++]=RT_CHILD_STOP;
        }
    }
    if(n==first) return block>0?fail(ENOTSUP):0;
    for(;;){
        NTSTATUS r=wait_children(handles,n,block);
        if(block<=0 && r==0x102) return 0;
        if(r<0 || r>=n || !receive_notice) return fail(EIO);
        if(r<first){
            if(rt_tty_interrupt()<0) return -1;
            continue;
        }
        unsigned source=sources[r];
        if(source==RT_CHILD || source==RT_CHILD_STOP){
            /* The auto-reset event belongs to waitpid(WUNTRACED). */
            if(source==RT_CHILD_STOP && NtSetEvent(handles[r],NULL)<0) return fail(EIO);
            children[indices[r]].notified=source;
        }
        return receive_notice(source);
    }
}

/* The main thread owns the child table. Worker reads must not take
   notices away from a shell waiting for SIGCHLD on its wakeup pipe. */
int *rt_thread_errno(void);
int rt_child_watch(void)
{
    if(!(watched&RT_CHILD) || rt_thread_errno()) return 0;
    for(int i=0;i<KIDS;++i) if(children[i].h && children[i].notified!=RT_CHILD) return 1;
    return 0;
}
int rt_poll_signals(void)
{
    if(rt_thread_errno()) return 0;
    if(!(watched&RT_CHILD) && !parent_control.notice[0] && !parent_control.notice[1]) return 0;
    int r=rt_wait_signal(~0u,0);
    return r>0?fail(EINTR):r;
}

static int create_control(Control *c)
{
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_INHERIT;
    ULONG rights=SYNCHRONIZE|EVENT_MODIFY_STATE;
    if(NtCreateEvent(&c->stop,rights,&oa,1,FALSE)<0 ||
       NtCreateEvent(&c->resume,rights,&oa,1,FALSE)<0 ||
       NtDuplicateObject(SELF,SELF,SELF,&c->owner,SYNCHRONIZE,OBJ_INHERIT,0)<0 ||
       ((rt_interrupt_event || rt_nested_controller) &&
        NtCreateEvent(&c->foreground,rights,&oa,0,FALSE)<0)){
        drop_control(c);
        return fail(EAGAIN);
    }
    return 0;
}

/* A child enters this point voluntarily. Never suspend a thread holding
   a shared descriptor or tty lock. Stop notifications do not reap it. */
int rt_job_pause(void)
{
    if(!parent_control.stop) return fail(ENOTSUP);
    /* Never strand a stopped child when its parent exits. The inherited
       process handle permits waiting only, never signalling or querying. */
    HANDLE handles[]={parent_control.resume,parent_control.owner};
    if(NtSetEvent(parent_control.stop,NULL)<0) return fail(EIO);
    NTSTATUS s=NtWaitForMultipleObjects(2,handles,1,FALSE,NULL);
    if(s==1) return fail(ECHILD);
    return s?fail(EIO):0;
}

int rt_job_continue(pid_t id)
{
    if(rt_stop_child(id,0)) return -1;
    for(int i=0;i<KIDS;i++){
        if(!children[i].h || children[i].id!=id) continue;
        if(!children[i].stopped) return fail(ENOTSUP);
        if(NtSetEvent(children[i].control.resume,NULL)<0) return fail(EIO);
        children[i].stopped=0;
        children[i].continued=1;
        children[i].notified=0;
        return 0;
    }
    return fail(ECHILD);
}
/* Group membership is a filter only. The owned child handle and a pending
   stop are still required to send a resume event. */
int rt_job_group(pid_t group,int resume)
{
    if(group<=0) return fail(EINVAL);
    int found=0;
    for(int i=0;i<KIDS;i++){
        pid_t id=children[i].id;
        if(!children[i].h || getpgid(id)!=group || rt_stop_child(id,0)) continue;
        if(!resume) return 0;
        if(children[i].stopped && !rt_job_continue(id)) found=1;
    }
    return found?0:fail(resume?ENOTSUP:ESRCH);
}

API NtTerminateProcess(HANDLE,NTSTATUS);
int rt_stop_child(pid_t id,int signal_number)
{
    if(id<=0 || (signal_number!=0 && signal_number!=9 && signal_number!=15)) return fail(EINVAL);
    for(int i=0;i<KIDS;i++){
        if(!children[i].h || children[i].id!=id) continue;
        /* Use the original process handle, never reopen a PID supplied by the shell. */
        HANDLE h=children[i].h;
        Id x=who(h);
        if(x.id!=(ULONG_PTR)id || x.ppid!=(children[i].loan?children[i].server:(ULONG)getpid())) return fail(ECHILD);
        LARGE_INTEGER zero={0};
        if(NtWaitForSingleObject(h,FALSE,&zero)!=0x102) return fail(ECHILD);
        NTSTATUS code=signal_number==9?KILLED_STATUS:128+signal_number;
        if(signal_number && children[i].loan)
            return NtTerminateJobObject(children[i].loan,code)<0?fail(EACCES):0;
        if(signal_number && NtTerminateProcess(h,code)<0) return fail(EACCES);
        return 0;
    }
    return fail(ECHILD);
}
int rt_fork_child(pid_t pid)
{
    for(int i=0;i<KIDS;i++)
        if(children[i].h && children[i].id==pid) return children[i].cloned;
    return 0;
}

int rt_notify_user(pid_t pid,int index)
{
    if((unsigned)index>=2) return fail(EINVAL);
    if(rt_stop_child(pid,0)) return -1;
    for(int i=0;i<KIDS;i++){
        if(!children[i].h || children[i].id!=pid || !children[i].cloned) continue;
        HANDLE event=children[i].control.notice[index];
        if(!event) break;
        return NtSetEvent(event,NULL)<0?fail(EIO):0;
    }
    return fail(ENOTSUP);
}

void rt_job_set_group(pid_t pid,pid_t group)
{
    if(!rt_interrupt_event && !rt_nested_controller) return;
    for(int i=0;i<KIDS;i++)
        if(children[i].stage && children[i].id==pid) children[i].group=group;
}

/* Bash hands the tty to the new group in each direct child. The private
   event proves that this stage made that request before executing. */
int rt_job_claim(void)
{
    if(!parent_control.foreground) return fail(EPERM);
    return NtSetEvent(parent_control.foreground,NULL)<0?fail(EIO):0;
}

API NtClearEvent(HANDLE);
void rt_job_reclaim(void)
{
    for(int i=0;i<KIDS;i++)
        if(children[i].control.foreground && NtClearEvent(children[i].control.foreground)<0)
            _exit(118);
}

/* Each job contains one direct child and its descendants, including the
   Native exec wrapper's target. Never reopen a PID or take a job handle
   from a terminal client. Stop downstream readers before their writers. */
int rt_interrupt_jobs(pid_t group,int confirmed)
{
    if((!rt_interrupt_event && !rt_nested_controller) || group<=0 || group==getpid())
        return fail(EINVAL);
    LARGE_INTEGER now={0};
    /* Some shells set the group in the child alone. The private event
       proves the child requested foreground input. Only our own stage
       handles are candidates, never a handle supplied by a terminal. */
    if(rt_nested_controller) for(int i=0;i<KIDS;i++){
        if(!children[i].stage || children[i].group ||
           NtWaitForSingleObject(children[i].control.foreground,FALSE,&now)!=0) continue;
        if(children[i].id==group || rt_stage_group(children[i].id)==group)
            children[i].group=group;
    }
    for(int i=0;!confirmed && i<KIDS;i++)
        if(children[i].stage && children[i].group==group &&
           NtWaitForSingleObject(children[i].control.foreground,FALSE,&now)==0) confirmed=1;
    if(!confirmed) return 0;
    int stopped=0;
    for(int i=KIDS-1;i>=0;i--){
        if(!children[i].stage || children[i].group!=group) continue;
        if(NtTerminateJobObject(children[i].stage,INTERRUPTED_STATUS)<0) return fail(EIO);
        stopped++;
    }
    return stopped;
}
int rt_vacancy(void)
{
    for(int j=0;j<KIDS;++j) if(!children[j].h) return j;
    return fail(EAGAIN);
}
pid_t rt_record_loan(int slot,const NxLease *r)
{
    Id x=who(r->process);
    if(!r->pid || x.id!=r->pid || x.ppid!=r->server || !r->job) _exit(115);
    children[slot].id=(pid_t)r->pid;
    children[slot].h=r->process;
    children[slot].loan=r->job;
    children[slot].server=r->server;
    children[slot].group=0;
    children[slot].cloned=0;
    children[slot].continued=0;
    children[slot].notified=0;
    return (pid_t)r->pid;
}

pid_t rt_record(int slot,NativeProcessInfo *v)
{
    Id x=who(v->process);
    if(!v->pid || x.id!=(ULONG_PTR)v->pid || x.ppid!=(ULONG_PTR)getpid() ||
       x.id>MAXLONG || !v->thread) _exit(115);
    children[slot].id=(pid_t)x.id;
    children[slot].h=v->process;
    children[slot].stage=NULL;
    children[slot].group=0;
    children[slot].cloned=0;
    children[slot].continued=0;
    children[slot].notified=0;
    return (pid_t)x.id;
}
enum ForkMode { PLAIN_FORK, JOB_FORK, EXEC_FORK };
static pid_t clone_process(enum ForkMode mode)
{
    extern int rt_has_threads(void);
    /* A threaded shell may only clone its main thread for the interval
       between fork and exec. Ordinary fork retains the single-thread rule. */
    if(rt_has_threads() && (mode!=EXEC_FORK || rt_thread_errno())) return fail(EAGAIN);
    int jobs=mode!=PLAIN_FORK;
    static NativeProcessInfo v;
    Control control={0};
    HANDLE receivers[2]={NULL,NULL};
    int slot=rt_vacancy();
    if(slot<0) return -1;
    int owner=getpid();
    if(rt_inherit_fds(TRUE)) return fail(EAGAIN);
    if((jobs && create_control(&control)) ||
       ((watched&(RT_USER1|RT_USER2)) && create_notices(&control,receivers))){
        for(int i=0;i<2;i++) if(receivers[i]) NtClose(receivers[i]);
        drop_control(&control);
        if(rt_inherit_fds(FALSE)) _exit(118);
        return fail(EAGAIN);
    }
    v.length=sizeof(v);
    ULONG flags=2;
    int interactive=jobs && (rt_interrupt_event || rt_nested_controller);
    if(interactive) flags|=1; /* Assign to a private job before the child can exec. */
#ifdef RENEW_PROFILE
    if(phase_suspended()) flags|=1;
#endif
    MARK(CLONE_BEGIN);
    rt_lock_cwd();
    NTSTATUS s=RtlCloneUserProcess(flags,NULL,NULL,NULL,&v);
    rt_unlock_cwd(s==0x129);
    MARK(s==0x129?CHILD_RETURN:CLONE_RETURN);
    if(rt_inherit_fds(FALSE)) _exit(118);
    if(jobs && (rt_inherit(control.stop,FALSE) || rt_inherit(control.resume,FALSE) ||
       (control.foreground && rt_inherit(control.foreground,FALSE)))) _exit(118);
    if(s==0x129){
        if(jobs && rt_inherit(control.owner,FALSE)) _exit(118);
        for(int i=0;i<2;i++){
            if(receivers[i] && rt_inherit(receivers[i],FALSE)) _exit(118);
            control.notice[i]=receivers[i];
        }
        if(getpid()==owner || getppid()!=owner) _exit(119);
        /* Old parent and sibling handles were not inherited. */
        rt_after_fork_io();
        rt_interrupt_event=NULL;
        rt_nested_controller=0;
        rt_native_waiter=1;
        rt_pending_signals=0;
        rt_child_times(NULL);
        parent_control=control;
        for(int j=0;j<KIDS;++j){
            children[j].h=NULL;
            children[j].loan=NULL;
            children[j].stage=NULL;
            children[j].control=(Control){0};
            children[j].stopped=0;
        }
        rt_tty_fork(owner,getpid());
        return 0;
    }
    for(int i=0;i<2;i++) if(receivers[i] && NtClose(receivers[i])<0) _exit(118);
    if(s){drop_control(&control);return fail(EAGAIN);}
    if(control.owner){
        if(NtClose(control.owner)<0) _exit(118);
        control.owner=NULL;
    }
    pid_t id=rt_record(slot,&v);
    if(interactive){
        HANDLE stage=NULL;
        if(NtCreateJobObject(&stage,JOB_OBJECT_ASSIGN_PROCESS|JOB_OBJECT_TERMINATE,NULL)<0 ||
           NtAssignProcessToJobObject(stage,v.process)<0){
            /* This clone has never run. Do not publish an uncontrolled stage. */
            if(NtTerminateProcess(v.process,125)<0 ||
               NtWaitForSingleObject(v.process,FALSE,NULL)!=0) _exit(118);
            if(stage) NtClose(stage);
            NtClose(v.process);
            NtClose(v.thread);
            children[slot].h=NULL;
            drop_control(&control);
            return fail(ENOTSUP);
        }
        children[slot].stage=stage;
    }
    children[slot].control=control;
    children[slot].cloned=1;
    rt_tty_fork(owner,id);
    MARK(CHILD_RECORDED);
    if(interactive){
        ULONG old;
        if(NtResumeThread(v.thread,&old)!=0 || old!=1) _exit(116);
    }
#ifdef RENEW_PROFILE
    else if(phase_suspended()) phase_resume(&v);
#endif
    NtClose(v.thread);
    MARK(THREAD_CLOSED);
    return id;
}
/* POSIX ordering. Snapshot the count before invoking application callbacks. */
NTSYSAPI VOID NTAPI RtlAcquireSRWLockExclusive(PSRWLOCK);
NTSYSAPI VOID NTAPI RtlReleaseSRWLockExclusive(PSRWLOCK);
typedef void (*ForkCallback)(void);
static struct { ForkCallback prepare,parent,child; } callbacks[32];
static LONG callback_count;
int pthread_atfork(ForkCallback prepare,ForkCallback parent,ForkCallback child)
{
    static SRWLOCK lock;
    RtlAcquireSRWLockExclusive(&lock);
    LONG i=callback_count;
    if(i<32){
        callbacks[i].prepare=prepare;
        callbacks[i].parent=parent;
        callbacks[i].child=child;
        InterlockedIncrement(&callback_count);
    }
    RtlReleaseSRWLockExclusive(&lock);
    return i<32?0:ENOMEM;
}
static pid_t fork_with_callbacks(enum ForkMode mode)
{
    LONG count=InterlockedCompareExchange(&callback_count,0,0);
    for(LONG i=count;i>0;--i) if(callbacks[i-1].prepare) callbacks[i-1].prepare();
    pid_t pid=clone_process(mode);
    int saved=errno;
    for(LONG i=0;i<count;++i){
        ForkCallback fn=pid?callbacks[i].parent:callbacks[i].child;
        if(fn) fn();
    }
    errno=saved;
    return pid;
}
pid_t fork(void){return fork_with_callbacks(PLAIN_FORK);}
pid_t rt_job_fork(void){return fork_with_callbacks(JOB_FORK);}
pid_t nx_fork_exec(void){return fork_with_callbacks(EXEC_FORK);}

pid_t waitpid(pid_t pid,int *status,int options)
{
    static HANDLE waits[KIDS*2+1];
    static int slots[KIDS*2+1];
    if((pid<=0 && pid!=-1) || (options & ~(WNOHANG|WUNTRACED|WCONTINUED))) return fail(EINVAL);
    int n=0;
    if(rt_interrupt_event) waits[n++]=rt_interrupt_event;
    for(int i=0;i<KIDS;++i) if(children[i].h && (pid==-1 || children[i].id==pid)){
        if((options&WCONTINUED) && children[i].continued){
            children[i].continued=0;
            if(status) *status=0x1ffff;
            return children[i].id;
        }
        waits[n]=children[i].h;slots[n++]=i;
        if((options&WUNTRACED) && children[i].control.stop && !children[i].stopped){
            waits[n]=children[i].control.stop;
            slots[n++]=i+KIDS;
        }
    }
    if(n==(rt_interrupt_event?1:0)) return fail(ECHILD);
    MARK(WAIT_BEGIN);
    NTSTATUS r;
    for(;;){
        r=wait_children(waits,n,!(options&WNOHANG));
        if(r!=0 || !rt_interrupt_event) break;
        if(rt_tty_interrupt()<0) return -1;
    }
    MARK(WAIT_RETURN);
    if(r==0x102 && (options&WNOHANG)) return 0;
    if(r<0 || r>=n) return fail(EIO);
    int j=slots[r]%KIDS;
    Id x=who(children[j].h);
    if(x.id!=(ULONG_PTR)children[j].id || x.ppid!=(children[j].loan?children[j].server:(ULONG)getpid())) _exit(114);
    if(slots[r]>=KIDS){
        children[j].continued=0;
        children[j].stopped=1;
        if(status) *status=(19<<8)|127; /* SIGSTOP */
        return children[j].id;
    }
    MARK(EXIT_VERIFIED);
    rt_tty_reap(children[j].id);
    rt_child_times(children[j].h);
    NtClose(children[j].h);children[j].h=NULL;
    if(children[j].loan) NtClose(children[j].loan);
    children[j].loan=NULL;
    if(children[j].stage) NtClose(children[j].stage);
    children[j].stage=NULL;
    drop_control(&children[j].control);
    children[j].stopped=0;
    MARK(PROCESS_CLOSED);
    if(status){
        ULONG signal=(ULONG)x.code-SIGNAL_STATUS;
        *status=x.code==INTERRUPTED_STATUS?2:x.code==KILLED_STATUS?9:
                signal>=1 && signal<32?(int)signal:(ULONG)x.code<=255?x.code<<8:0xffff;
    }
    return children[j].id;
}
