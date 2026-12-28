#pragma once
#include <process.h>

static BOOL warm_gate(Launch *child)
{
    HANDLE ready=CreateEventW(NULL,FALSE,FALSE,NULL);
    if(!ready) return FALSE;
    child->release=CreateEventW(NULL,FALSE,FALSE,NULL);
    WarmGate gate={.magic=NS_WARM,.parent=GetCurrentProcessId(),.child=child->pi.dwProcessId};
#ifdef NX_SHARED_HOST
    gate.magic=NS_SHARED_GATE;
#endif
    BOOL ok=FALSE;
    if(child->release &&
       DuplicateHandle(GetCurrentProcess(),ready,child->pi.hProcess,&gate.ready,EVENT_MODIFY_STATE,FALSE,0) &&
       DuplicateHandle(GetCurrentProcess(),child->release,child->pi.hProcess,&gate.release,SYNCHRONIZE,FALSE,0)){
        child->box->gate=gate;
        HANDLE waits[]={child->pi.hProcess,ready};
#ifdef NX_POOL_HOST
        LIFE_POINT(8);
#endif
        if(ResumeThread(child->pi.hThread)==1)
            ok=WaitForMultipleObjects(2,waits,FALSE,2000)==WAIT_OBJECT_0+1;
    }
#ifdef NX_PROMPT_TIMING
    if(ok) child->warm_ready=life_now();
#endif
    CloseHandle(ready);
    return ok;
}

static BOOL warm_owned(Launch *child,const WCHAR *path)
{
    LaunchUser user={0};
    BOOL member=FALSE;
    return child->joined && owned_image(&child->pi,path) &&
           ordinary_user(&user,GetCurrentProcess(),TRUE) &&
           ordinary_user(&user,child->pi.hProcess,FALSE) &&
           IsProcessInJob(child->pi.hProcess,child->job,&member) && member &&
           WaitForSingleObject(child->pi.hProcess,0)==WAIT_TIMEOUT;
}

Launch *ns_prewarm(const WCHAR *name)
{
    if(!name || !session.count) return NULL;
    WCHAR empty[2]={0};
    ULONG closed[3]={0};
    int pid;
    Launch *child=prepare_native(name,L"",empty,closed,NULL,&pid,FALSE,
                                 session.entry[0].base,
#ifdef NX_SHARED_HOST
                                 NS_TOOL);
#else
                                 NS_LATE);
#endif
    if(child && !warm_gate(child)){
        ns_release(child);
        return NULL;
    }
    return child;
}

struct WarmSlot {
    WCHAR name[65];
    Launch *child;
    HANDLE worker;
};

static unsigned __stdcall warm_worker(void *arg)
{
    WarmSlot *slot=arg;
#ifdef NX_POOL_HOST
    if(serialize_generic) AcquireSRWLockExclusive(&start_lock);
#endif
    slot->child=ns_prewarm(slot->name);
#ifdef NX_POOL_HOST
    if(serialize_generic) ReleaseSRWLockExclusive(&start_lock);
#endif
    return 0;
}

WarmSlot *ns_queue_warm(const WCHAR *name)
{
    if(!name || !*name || wcsnlen(name,65)>=65) return NULL;
    WarmSlot *slot=calloc(1,sizeof *slot);
    if(!slot) return NULL;
    if(!wcscpy_s(slot->name,ARRAYSIZE(slot->name),name))
        slot->worker=(HANDLE)_beginthreadex(NULL,0,warm_worker,slot,0,NULL);
    if(slot->worker) return slot;
    free(slot);
    return NULL;
}

Launch *ns_take_warm(WarmSlot *slot)
{
    if(!slot || WaitForSingleObject(slot->worker,INFINITE)!=WAIT_OBJECT_0) return NULL;
    CloseHandle(slot->worker);
    Launch *child=slot->child;
    free(slot);
    if(child && !warm_owned(child,child->late_path)){
        ns_release(child);
        return NULL;
    }
    return child;
}

static int bind_warm_at(Launch *child,const WCHAR *const argv[],const WCHAR *const envp[],
                        const WCHAR *cwd,const NsFd *fds,size_t count,const NsMounts *mounts)
{
    if(!child || !child->late_image || InterlockedCompareExchange(&child->late_state,1,0)) return 0;
    if(!cwd || count>NS_FDS || (count && !fds) ||
       !warm_owned(child,child->late_path)) return 0;
    NsBinding *b=calloc(1,sizeof *b);
    if(!b) return 0;
    int result=0;
    ULONG kind[3]={0};
    HANDLE handles[3]={0};
    LaunchOffer offer={.magic=NS_LAUNCH,.parent=GetCurrentProcessId(),.child=child->pi.dwProcessId};
    if(wcsnlen(cwd,NS_BASE)==NS_BASE || wcscpy_s(b->cwd,NS_BASE,cwd) ||
       !ns_valid_cwd(b->cwd,mounts) ||
       !ns_pack_vector(b->text,argv,&b->args,&b->argc,FALSE) ||
       !ns_pack_vector(b->text+b->args,envp,&b->env,NULL,TRUE) ||
       !ns_valid_vectors(b)) goto done;
    child->late_dir=lock_path(b->cwd,TRUE);
    if(!child->late_dir) goto done;
    for(size_t i=0;i<count;i++){
        NsFd f=fds[i];
        if(!f.kind && !f.handle) continue;
        DWORD flags;
        if(!f.kind || !GetHandleInformation(f.handle,&flags) || (flags&HANDLE_FLAG_INHERIT)) goto done;
        if(i<3){
            kind[i]=f.kind;
            handles[i]=f.handle;
        }else{
            if(f.kind<NS_READER || f.kind>NS_APPEND_FILE ||
               GetFileType(f.handle)!=(DWORD)(f.kind<=NS_WRITER?FILE_TYPE_PIPE:FILE_TYPE_DISK) ||
               !duplicate(child,f.handle,&b->extra[i-3].handle)) goto done;
            b->extra[i-3].kind=f.kind;
        }
    }
    if(!bind_native(child,&offer,kind,handles)) goto done;
    volatile NsWarmMailbox *box=(volatile NsWarmMailbox *)child->box;
    memcpy((void *)&box->binding,b,offsetof(NsBinding,text)+(b->args+b->env)*sizeof(WCHAR));
    box->launch.mounts=*mounts;
    box->launch.offer=offer;
    result=(int)child->pi.dwProcessId;
    InterlockedExchange(&child->late_state,2);
done:
    SecureZeroMemory(b,sizeof *b);
    free(b);
    return result;
}

int ns_bind_warm(Launch *child,const WCHAR *const argv[],const WCHAR *const envp[],
                 const WCHAR *cwd,const NsFd *fds,size_t count)
{
    return bind_warm_at(child,argv,envp,cwd,fds,count,&session);
}
