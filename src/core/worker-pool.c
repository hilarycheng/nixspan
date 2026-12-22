#include <windows.h>
#include <sddl.h>
#include <stdlib.h>
#include "worker-pool.h"
#include "worker-binding.h"
#include "launch-checks.h"

#ifdef NX_POOL_HOST
#include "lifecycle/pool-clock.h"
#define BIRTH(at) (w->clock.at=life_now())
#define MEASURE(expr) ((void)(expr))
#else
#define BIRTH(at) ((void)0)
#define MEASURE(expr) ((void)0)
#endif

typedef struct {
    HANDLE job,process,map,ready,go,stop,image,dir,complete;
    HANDLE limit,after;
    NxDaemon *publisher;
    NxTicket reservation;
    LONG aborted;
    NxDispatch *dispatch;
#ifdef NX_POOL_HOST
    BirthClock clock;
    HANDLE primary;
#endif
    LONG refs;
    BOOL ok,expired;
} Worker;

static void drop(Worker *w)
{
    if(!w || InterlockedDecrement(&w->refs)) return;
    if(w->job) CloseHandle(w->job);
    if(w->limit) CloseHandle(w->limit);
    if(w->after) CloseHandle(w->after);
    if(w->publisher) nx_daemon_release(w->publisher);
    if(w->complete) CloseHandle(w->complete);
    if(w->process) CloseHandle(w->process);
#ifdef NX_POOL_HOST
    if(w->primary) CloseHandle(w->primary);
#endif
    if(w->dispatch) UnmapViewOfFile(w->dispatch);
    if(w->map) CloseHandle(w->map);
    if(w->ready) CloseHandle(w->ready);
    if(w->go) CloseHandle(w->go);
    if(w->stop) CloseHandle(w->stop);
    if(w->image) CloseHandle(w->image);
    if(w->dir) CloseHandle(w->dir);
    free(w);
}

static HANDLE worker_token(const LaunchUser *user)
{
    HANDLE parent,restricted=NULL;
    SID_AND_ATTRIBUTES deny={(PSID)user->user,0};
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_ASSIGN_PRIMARY|TOKEN_ADJUST_DEFAULT|
                         TOKEN_DUPLICATE|TOKEN_QUERY,&parent)) return NULL;
    BYTE ids[2][SECURITY_MAX_SID_SIZE];
    WELL_KNOWN_SID_TYPE type[]={WinRestrictedCodeSid,WinBuiltinUsersSid};
    SID_AND_ATTRIBUTES allow[ARRAYSIZE(type)]={0};
    BOOL ok=TRUE;
    for(size_t i=0;ok && i<ARRAYSIZE(type);i++){
        DWORD size=sizeof ids[i];
        ok=CreateWellKnownSid(type[i],NULL,ids[i],&size);
        allow[i].Sid=ids[i];
    }
    if(ok) ok=CreateRestrictedToken(parent,DISABLE_MAX_PRIVILEGE,1,&deny,0,NULL,ARRAYSIZE(allow),allow,&restricted);
    CloseHandle(parent);
    if(!ok) return NULL;
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD size=sizeof sid;
    TOKEN_MANDATORY_LABEL label={{sid,SE_GROUP_INTEGRITY}};
    if(!CreateWellKnownSid(WinLowLabelSid,NULL,sid,&size) ||
       !SetTokenInformation(restricted,TokenIntegrityLevel,&label,sizeof label+size)){
        CloseHandle(restricted);
        return NULL;
    }
    return restricted;
}

static BOOL denied_user(HANDLE token)
{
    union { TOKEN_USER user; BYTE data[256]; } info;
    DWORD n;
    return IsTokenRestricted(token) && GetTokenInformation(token,TokenUser,&info,sizeof info,&n) &&
           (info.user.User.Attributes&SE_GROUP_USE_FOR_DENY_ONLY);
}

static BOOL channel(Worker *w,HANDLE io[4])
{
    w->map=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(NxDispatch),NULL);
    if(!w->map) return FALSE;
    w->dispatch=MapViewOfFile(w->map,FILE_MAP_WRITE,0,0,sizeof(NxDispatch));
    w->ready=CreateEventW(NULL,TRUE,FALSE,NULL);
    w->stop=CreateEventW(NULL,TRUE,FALSE,NULL);
    w->go=CreateEventW(NULL,TRUE,FALSE,NULL);
    HANDLE me=GetCurrentProcess();
    return w->dispatch && w->ready && w->stop && w->go &&
        DuplicateHandle(me,w->map,me,&io[0],FILE_MAP_READ,TRUE,0) &&
        DuplicateHandle(me,w->ready,me,&io[1],EVENT_MODIFY_STATE,TRUE,0) &&
        DuplicateHandle(me,w->stop,me,&io[2],SYNCHRONIZE,TRUE,0) &&
        DuplicateHandle(me,w->go,me,&io[3],SYNCHRONIZE,TRUE,0);
}

static BOOL in_job(const Worker *w)
{
    BOOL joined;
    DWORD count;
    return w->process && GetProcessHandleCount(w->process,&count) && count<=96 &&
           IsProcessInJob(w->process,w->job,&joined) && joined &&
           (!w->limit || (IsProcessInJob(w->process,w->limit,&joined) && joined)) &&
           WaitForSingleObject(w->process,0)==WAIT_TIMEOUT;
}

static BOOL launch_worker(Worker *w)
{
    BIRTH(start);
    WCHAR dir[MAX_PATH],path[MAX_PATH],line[144],env[MAX_PATH+16]=L"SystemRoot=";
    LaunchUser user={0};
    DWORD n=GetModuleFileNameW(NULL,dir,MAX_PATH);
    if(!n || n>=MAX_PATH || dir[1]!=':' || dir[2]!='\\' || !ordinary_user(&user,GetCurrentProcess(),TRUE)) return FALSE;
    WCHAR *leaf=wcsrchr(dir,L'\\');
    if(!leaf || leaf<=dir+2) return FALSE;
    *leaf=0;
    n=GetSystemWindowsDirectoryW(env+11,MAX_PATH);
    if(!n || n>=MAX_PATH || swprintf_s(path,MAX_PATH,L"%ls\\nxworker.exe",dir)<0 ||
       !(w->dir=nx_pin(dir,TRUE)) || !(w->image=nx_pin(path,FALSE))) return FALSE;
    BIRTH(image);
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,FALSE};
    PROCESS_INFORMATION pi={0};
    STARTUPINFOEXW si={0};
    HANDLE io[4]={0},token=worker_token(&user),actual=NULL;
    BIRTH(token);
    BOOL ok=FALSE,initialized=FALSE;
    SIZE_T bytes=0;
    DWORD64 mitigation=PROCESS_CREATION_MITIGATION_POLICY_WIN32K_SYSTEM_CALL_DISABLE_ALWAYS_ON;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|
        JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    limits.ProcessMemoryLimit=NX_WORKER_KIB*1024;
    w->job=CreateJobObjectW(NULL,NULL);
    HANDLE jobs[]={w->limit,w->job};
    if(w->after){
        DWORD status=WaitForSingleObject(w->after,4500);
        CloseHandle(w->after);
        w->after=NULL;
        w->expired=status==WAIT_TIMEOUT;
        if(status!=WAIT_OBJECT_0) goto done;
    }
    if(w->limit && InterlockedCompareExchange(&w->aborted,0,0)) goto done;
    if(!token || !w->job || !SetInformationJobObject(w->job,JobObjectExtendedLimitInformation,
       &limits,sizeof limits) || !channel(w,io) ||
       swprintf_s(line,ARRAYSIZE(line),L"nxworker.exe %p %p %p %p",io[0],io[1],io[2],io[3])<0) goto done;
    InitializeProcThreadAttributeList(NULL,3,0,&bytes);
    if(!bytes || bytes>65536) goto done;
    si.lpAttributeList=malloc(bytes);
    if(!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList,3,0,&bytes)) goto done;
    initialized=TRUE;
    si.StartupInfo.cb=sizeof si;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;RC;;;OW)",
           SDDL_REVISION_1,&sa.lpSecurityDescriptor,NULL) ||
       !UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
           io,sizeof io,NULL,NULL) ||
       !UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
           w->limit?jobs:jobs+1,w->limit?sizeof jobs:sizeof w->job,NULL,NULL) ||
       !UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY,
           &mitigation,sizeof mitigation,NULL,NULL)) goto done;
    BIRTH(create);
    if(!CreateProcessAsUserW(token,path,line,&sa,&sa,TRUE,CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT|
           EXTENDED_STARTUPINFO_PRESENT|DETACHED_PROCESS,env,dir,&si.StartupInfo,&pi)) goto done;
    BIRTH(created);
    w->process=pi.hProcess;
    user.level=SECURITY_MANDATORY_LOW_RID;
    if(!owned_image(&pi,path) || !ordinary_user(&user,w->process,FALSE) || !in_job(w) ||
       !OpenProcessToken(w->process,TOKEN_QUERY,&actual) || !denied_user(actual)) goto done;
    BIRTH(resume);
    if(ResumeThread(pi.hThread)!=1) goto done;
    HANDLE waits[]={w->process,w->ready};
    ok=WaitForMultipleObjects(2,waits,FALSE,2000)==WAIT_OBJECT_0+1 && in_job(w);
    BIRTH(ready);
#ifdef NX_POOL_HOST
    if(ok){
        w->primary=pi.hThread;
        pi.hThread=NULL;
    }
#endif
done:
    if(actual) CloseHandle(actual);
    if(pi.hThread) CloseHandle(pi.hThread);
    if(token) CloseHandle(token);
    if(sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
    if(initialized) DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    for(int i=0;i<4;i++) if(io[i]) CloseHandle(io[i]);
    return ok;
}

typedef struct {
    Worker *worker;
    NxTicket ticket;
    BOOL pending;
    ULONGLONG created;
} Slot;

struct NxPool {
    NxDaemon *daemon;
    HANDLE limit;
    DWORD owner;
    unsigned depth;
    Slot slots[2];
    NsMounts mounts;
};

static void CALLBACK background(PTP_CALLBACK_INSTANCE instance,void *arg)
{
    (void)instance;
    Worker *w=arg;
    w->ok=!InterlockedCompareExchange(&w->aborted,0,0) && launch_worker(w);
    if(w->ok && w->publisher)
        w->ok=nx_ready(w->publisher,&w->reservation)==NX_GRANTED;
    SetEvent(w->complete);
    drop(w);
}

static void discard(Slot *s)
{
    if(s->pending) InterlockedExchange(&s->worker->aborted,1);
    drop(s->worker);
    *s=(Slot){0};
}

static BOOL fail_pool(NxPool *pool)
{
    for(unsigned i=0;i<pool->depth;i++) discard(&pool->slots[i]);
    nx_daemon_close(pool->daemon);
    pool->daemon=NULL;
    return FALSE;
}

void nx_pool_close(NxPool *pool)
{
    if(!pool) return;
    fail_pool(pool);
    if(pool->limit) CloseHandle(pool->limit);
    free(pool);
}

NxPool *nx_pool_open(const NsMounts *mounts,unsigned depth)
{
    if(!depth || depth>2 || !mounts || !mounts->count || mounts->count>NS_MOUNTS) return NULL;
    for(ULONG i=0;i<mounts->count;i++){
        const WCHAR *base=mounts->entry[i].base;
        if(!base[0] || !wmemchr(base,0,NS_BASE)) return NULL;
    }
    NxPool *pool=calloc(1,sizeof *pool);
    if(!pool) return NULL;
    pool->owner=GetCurrentThreadId();
    pool->depth=depth;
    pool->mounts=*mounts;
    pool->daemon=nx_daemon_open();
    if(!pool->daemon){free(pool);return NULL;}
    return pool;
}

NxPool *nx_pool_open_parallel(const NsMounts *mounts,unsigned depth)
{
    NxPool *pool=nx_pool_open(mounts,depth);
    if(!pool) return NULL;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|
        JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_JOB_MEMORY;
    limits.BasicLimitInformation.ActiveProcessLimit=depth;
    limits.JobMemoryLimit=depth*NX_WORKER_KIB*1024;
    pool->limit=CreateJobObjectW(NULL,NULL);
    if(!pool->limit || !SetInformationJobObject(pool->limit,JobObjectExtendedLimitInformation,
       &limits,sizeof limits) || !nx_daemon_share(pool->daemon)){
        nx_pool_close(pool);
        return NULL;
    }
    return pool;
}

static BOOL start_slot(NxPool *pool,Slot *s,BOOL async,HANDLE after)
{
    s->created=GetTickCount64();
    if(nx_reserve(pool->daemon,NX_UTILITY,NX_WORKER_KIB,NX_PARENT_HANDLES,&s->ticket)!=NX_GRANTED)
        return fail_pool(pool);
    Worker *w=s->worker=calloc(1,sizeof *w);
    if(!w) return fail_pool(pool);
    w->refs=1;
    if(pool->limit){
        HANDLE me=GetCurrentProcess();
        if(!DuplicateHandle(me,pool->limit,me,&w->limit,0,FALSE,DUPLICATE_SAME_ACCESS) ||
           (after && !DuplicateHandle(me,after,me,&w->after,SYNCHRONIZE,FALSE,0)))
            return fail_pool(pool);
        w->publisher=pool->daemon;
        nx_daemon_retain(w->publisher);
        w->reservation=s->ticket;
    }
    BIRTH(queued);
    if(async){
        w->complete=CreateEventW(NULL,TRUE,FALSE,NULL);
        if(!w->complete) return fail_pool(pool);
        s->pending=TRUE;
        InterlockedIncrement(&w->refs);
        if(TrySubmitThreadpoolCallback(background,w,NULL)) return TRUE;
        drop(w);
        return fail_pool(pool);
    }
    if(!launch_worker(w) || nx_ready(pool->daemon,&s->ticket)!=NX_GRANTED) return fail_pool(pool);
    return TRUE;
}

static BOOL collect(NxPool *pool,BOOL wait,HANDLE cancel)
{
    for(unsigned i=0;i<pool->depth;i++){
        Slot *s=&pool->slots[i];
        if(!s->worker) continue;
        if(s->pending){
            HANDLE waits[]={s->worker->complete,cancel};
            MEASURE(active.wait-=life_now());
            DWORD status=WaitForMultipleObjects(cancel?2:1,waits,FALSE,wait?2500:0);
            MEASURE(active.wait+=life_now());
            if(cancel && status==WAIT_OBJECT_0+1) return FALSE;
            if(!wait && status==WAIT_TIMEOUT) continue;
            if(status!=WAIT_OBJECT_0) return fail_pool(pool);
            if(s->worker->expired){
                if(nx_retire(pool->daemon,&s->ticket)!=NX_GRANTED) return fail_pool(pool);
                discard(s);
                continue;
            }
            if(!s->worker->ok) return fail_pool(pool);
            s->pending=FALSE;
            if(!pool->limit && GetTickCount64()-s->created<4500 &&
               nx_ready(pool->daemon,&s->ticket)!=NX_GRANTED)
                return fail_pool(pool);
        }
        if(GetTickCount64()-s->created>=4500 || !in_job(s->worker)){
            if(nx_retire(pool->daemon,&s->ticket)!=NX_GRANTED) return fail_pool(pool);
            if(pool->limit && WaitForSingleObject(s->worker->process,0)!=WAIT_OBJECT_0){
                if(!in_job(s->worker) || !SetEvent(s->worker->stop) ||
                   WaitForSingleObject(s->worker->process,500)!=WAIT_OBJECT_0) return fail_pool(pool);
            }
            discard(s);
        }
    }
    return TRUE;
}

static BOOL available(const NxPool *pool)
{
    return pool && pool->owner==GetCurrentThreadId() && pool->daemon;
}

static BOOL replenish(NxPool *pool,Slot *taken,HANDLE after)
{
    for(unsigned i=0;i<pool->depth;i++){
        Slot *s=&pool->slots[i];
        if(!s->worker && !start_slot(pool,s,TRUE,s==taken?after:NULL)) return FALSE;
    }
    return TRUE;
}

BOOL nx_pool_fill(NxPool *pool)
{
    if(!available(pool) || !collect(pool,TRUE,NULL)) return FALSE;
    if(pool->limit) return replenish(pool,NULL,NULL) && collect(pool,TRUE,NULL);
    for(unsigned i=0;i<pool->depth;i++)
        if(!pool->slots[i].worker && !start_slot(pool,&pool->slots[i],FALSE,NULL)) return FALSE;
    return TRUE;
}

static void refill(NxPool *pool)
{
    Slot *empty=NULL;
    for(unsigned i=0;i<pool->depth;i++){
        Slot *s=&pool->slots[i];
        if(s->pending) return;
        if(!s->worker) empty=s;
    }
    if(empty) start_slot(pool,empty,TRUE,NULL);
}

static BOOL wait_first(NxPool *pool,HANDLE cancel)
{
    HANDLE waits[3];
    DWORD n=0;
    if(cancel) waits[n++]=cancel;
    for(unsigned i=0;i<pool->depth;i++){
        Slot *s=&pool->slots[i];
        if(s->pending) waits[n++]=s->worker->complete;
    }
    MEASURE(active.wait-=life_now());
    DWORD status=WaitForMultipleObjects(n,waits,FALSE,2500);
    MEASURE(active.wait+=life_now());
    if(cancel && status==WAIT_OBJECT_0) return FALSE;
    if(status>=WAIT_OBJECT_0+n) return fail_pool(pool);
    return collect(pool,FALSE,cancel);
}

static Slot *take(NxPool *pool,NxCommand cmd,HANDLE cancel,NxSource *source)
{
    BOOL ready=FALSE,pending=FALSE;
    if(!collect(pool,FALSE,cancel)) return NULL;
    for(unsigned i=0;i<pool->depth;i++){
        if(pool->slots[i].pending) pending=TRUE;
        else if(pool->slots[i].worker) ready=TRUE;
    }
    *source=NX_HIT;
    if(!ready && pool->limit){
        *source=pending?NX_REFILL:NX_COLD;
        if(!replenish(pool,NULL,NULL) || !wait_first(pool,cancel)) return NULL;
        ready=TRUE;
    }
    if(!ready && pending){
        *source=NX_REFILL;
        if(!collect(pool,TRUE,cancel)) return NULL;
        ready=pool->slots[0].worker || pool->slots[1].worker;
    }
    if(!ready){
        *source=NX_COLD;
        if(!start_slot(pool,&pool->slots[0],FALSE,NULL)) return NULL;
    }
    NxTicket ticket;
    if(nx_claim(pool->daemon,cmd,&ticket)==NX_GRANTED){
        for(unsigned i=0;i<pool->depth;i++){
            Slot *s=&pool->slots[i];
            if(pool->limit && s->pending && s->ticket.id==ticket.id){
                if(WaitForSingleObject(s->worker->complete,2500)!=WAIT_OBJECT_0 || !s->worker->ok) break;
                s->pending=FALSE;
            }
            if(s->worker && !s->pending && s->ticket.id==ticket.id &&
               ticket.command==(uint32_t)cmd && in_job(s->worker)){
                s->ticket=ticket;
                return s;
            }
        }
    }
    fail_pool(pool);
    return NULL;
}

static BOOL streams(NxCommand cmd,const NsFd *fds,size_t count)
{
    if(count>NS_FDS || (count && !fds)) return FALSE;
    if(cmd==NX_DATE && count<2) return FALSE;
    for(size_t i=0;i<count;i++){
        if(i==1 && cmd==NX_DATE){
            DWORD flags;
            if(fds[i].kind!=NS_WRITER || !GetHandleInformation(fds[i].handle,&flags) ||
               (flags&HANDLE_FLAG_INHERIT) || GetFileType(fds[i].handle)!=FILE_TYPE_PIPE) return FALSE;
        }else if(fds[i].kind || fds[i].handle) return FALSE;
    }
    return TRUE;
}

static DWORD finish(Worker *w,HANDLE cancel,DWORD timeout)
{
    HANDLE waits[]={w->process,cancel};
    DWORD result=WaitForMultipleObjects(cancel?2:1,waits,FALSE,timeout),rc;
    if(result==WAIT_OBJECT_0) return GetExitCodeProcess(w->process,&rc)?rc:125;
    SetEvent(w->stop);
    if(WaitForSingleObject(w->process,100)==WAIT_TIMEOUT && in_job(w)){
        if(TerminateJobObject(w->job,130)) WaitForSingleObject(w->process,500);
    }
    return result==WAIT_OBJECT_0+1?130:result==WAIT_TIMEOUT?124:125;
}

DWORD nx_pool_run(NxPool *pool,NxCommand cmd,const WCHAR *const argv[],const WCHAR *const envp[],
                  const WCHAR *cwd,const NsFd *fds,size_t count,HANDLE cancel,DWORD timeout,NxSource *source)
{
    if(!available(pool) || !source || !timeout || timeout>60000 || !cwd ||
       (cmd!=NX_TRUE && cmd!=NX_DATE) || !streams(cmd,fds,count)) return 125;
    *source=0;
    if(cancel && WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) return 130;
    HANDLE dir=NULL;
    MEASURE(active.bind_start=life_now());
    NsBinding *b=calloc(1,sizeof *b);
    if(!b) return 125;
    DWORD result=125;
    if(wcsnlen(cwd,NS_BASE)>=NS_BASE || wcscpy_s(b->cwd,NS_BASE,cwd) ||
       !ns_valid_cwd(b->cwd,&pool->mounts) || !(dir=nx_pin(b->cwd,TRUE)) ||
       !ns_pack_vector(b->text,argv,&b->args,&b->argc,FALSE) ||
       !ns_pack_vector(b->text+b->args,envp,&b->env,NULL,TRUE) || !nx_args(cmd,b)) goto done;
    MEASURE(active.bind=life_now()-active.bind_start);
    Slot *s=take(pool,cmd,cancel,source);
    if(!s){
        if(cancel && pool->daemon) result=130;
        goto done;
    }
    Slot running={0};
    ULONGLONG claimed=pool->limit?GetTickCount64():0;
    Worker *w=s->worker;
    MEASURE(active.born=w->clock);
    MEASURE(active.bind_start=life_now());
    NxDispatch *d=w->dispatch;
    if(cmd==NX_DATE && !DuplicateHandle(GetCurrentProcess(),fds[1].handle,w->process,&d->output,
                                       FILE_WRITE_DATA|SYNCHRONIZE,FALSE,0)) goto failed;
    memcpy(&d->binding,b,offsetof(NsBinding,text)+(b->args+b->env)*sizeof(WCHAR));
    MEASURE(d->exit_mode=exit_mode);
    d->command=cmd;
    d->magic=NX_WORKER_MAGIC;
    MEASURE(active.bind+=life_now()-active.bind_start);
    if(nx_consume(pool->daemon,&s->ticket)!=NX_GRANTED) goto failed;
    if(pool->limit){
        Slot *taken=s;
        running=*s;
        *taken=(Slot){0};
        s=&running;
        if(!replenish(pool,taken,w->process)) goto failed;
    }else{
        refill(pool);
        if(!pool->daemon) goto done;
    }
    if(cancel && WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT){
        result=130;
        discard(s);
        goto done;
    }
    MEASURE(active.startup=cpu_clock(w->process));
    MEASURE(active.dispatch=life_now());
    if(!SetEvent(w->go)) goto failed;
#ifdef NX_POOL_HOST
    if(WaitForSingleObject(w->primary,timeout)!=WAIT_OBJECT_0) goto failed;
    active.primary=life_now();
#endif
    result=finish(w,cancel,timeout);
    MEASURE(active.exited=life_now());
    MEASURE(active.final=cpu_clock(w->process));
    discard(s);
    MEASURE(active.closed=life_now()-active.exited);
    if(pool->limit){
        if(GetTickCount64()-claimed>=4500 && collect(pool,FALSE,NULL)) replenish(pool,NULL,NULL);
    }else if(!result) refill(pool);
    goto done;
failed:
    discard(&running);
    fail_pool(pool);
done:
    MEASURE(active.close_start=life_now());
    if(dir) CloseHandle(dir);
    SecureZeroMemory(b,sizeof *b);
    free(b);
    MEASURE(active.closed+=life_now()-active.close_start);
    return result;
}
