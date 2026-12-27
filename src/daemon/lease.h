#include "core/tool-pair.h"

static SRWLOCK clients_lock=SRWLOCK_INIT;
typedef struct {
    HANDLE process,image,module,helpers,owner,server;
    PTP_WAIT owner_wait,exit_wait;
    DWORD pid;
    BOOL tmux;
} Lease;
static Lease leases[64];
static BYTE session_key[NX_KEY];

static void unpin_images(Lease *lease)
{
    if(lease->image) CloseHandle(lease->image);
    if(lease->module) CloseHandle(lease->module);
    lease->image=lease->module=NULL;
}

/* An idle pool can sleep between sweeps. Release the two file pins as
   soon as their worker exits. Only this callback touches these fields
   until sweep drains the wait. Never acquire clients_lock from here. */
static void CALLBACK worker_exited(PTP_CALLBACK_INSTANCE instance,void *context,
                                   PTP_WAIT wait,TP_WAIT_RESULT result)
{
    (void)instance;
    (void)wait;
    Lease *lease=context;
    if(result!=WAIT_OBJECT_0) return;
    if(lease->helpers){
        /* The process can signal just before the last job count drops.
           Check once more in that case. A live helper keeps both pins. */
        for(unsigned attempt=0;;attempt++){
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION job;
            if(!QueryInformationJobObject(lease->helpers,JobObjectBasicAccountingInformation,
                                          &job,sizeof job,NULL)) return;
            if(!job.ActiveProcesses) break;
            if(job.ActiveProcesses>1 || attempt) return;
            Sleep(1);
        }
    }
    unpin_images(lease);
}

static void drain_wait(PTP_WAIT *wait)
{
    if(!*wait) return;
    SetThreadpoolWait(*wait,NULL,NULL);
    WaitForThreadpoolWaitCallbacks(*wait,TRUE);
    CloseThreadpoolWait(*wait);
    *wait=NULL;
}

/* A shell stage can die before the leased worker sees its interrupt.
   Do not wait for the next pool refill to cancel the worker's whole job.
   sweep() drains this callback before reusing either handle or slot. */
static void CALLBACK owner_exited(PTP_CALLBACK_INSTANCE instance,void *context,
                                  PTP_WAIT wait,TP_WAIT_RESULT result)
{
    (void)instance;
    (void)wait;
    Lease *lease=context;
    if(result==WAIT_OBJECT_0 && WaitForSingleObject(lease->process,0)==WAIT_TIMEOUT)
        TerminateJobObject(lease->helpers,125);
}

static void sweep(BOOL all)
{
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(!leases[i].process && !leases[i].server) continue;
        if(leases[i].server){
            if(!all && WaitForSingleObject(leases[i].server,0)==WAIT_TIMEOUT){
                if(leases[i].process && WaitForSingleObject(leases[i].process,0)==WAIT_OBJECT_0){
                    CloseHandle(leases[i].process);
                    CloseHandle(leases[i].owner);
                    leases[i].process=leases[i].owner=NULL;
                }
                continue;
            }
            CloseHandle(leases[i].server);
            leases[i].server=NULL;
        }
        if(!all && leases[i].process && WaitForSingleObject(leases[i].process,0)!=WAIT_OBJECT_0){
            if(!leases[i].owner || WaitForSingleObject(leases[i].owner,0)==WAIT_TIMEOUT) continue;
            /* The caller died. Our membership check must not keep its job alive. */
            TerminateJobObject(leases[i].helpers,125);
        }
        drain_wait(&leases[i].exit_wait);
        drain_wait(&leases[i].owner_wait);
        if(leases[i].owner) CloseHandle(leases[i].owner);
        leases[i].owner=NULL;
        if(leases[i].process) CloseHandle(leases[i].process);
        unpin_images(&leases[i]);
        if(leases[i].helpers) CloseHandle(leases[i].helpers);
        leases[i].helpers=NULL;
        leases[i].process=NULL;
    }
}

ULONG pool_outstanding(void)
{
    ULONG count=0;
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++) if(leases[i].process || leases[i].server) count++;
    ReleaseSRWLockExclusive(&clients_lock);
    return count;
}

BOOL pool_services(void)
{
    BOOL live=FALSE;
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++) if(leases[i].server){live=TRUE;break;}
    ReleaseSRWLockExclusive(&clients_lock);
    return live;
}

BOOL pool_is_server(HANDLE pipe)
{
    DWORD pid;
    if(!GetNamedPipeClientProcessId(pipe,&pid) || !pid) return FALSE;
    BOOL found=FALSE;
    AcquireSRWLockShared(&clients_lock);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        HANDLE server=leases[i].server;
        if(server && GetProcessId(server)==pid && WaitForSingleObject(server,0)==WAIT_TIMEOUT){
            found=TRUE;
            break;
        }
    }
    ReleaseSRWLockShared(&clients_lock);
    return found;
}

HANDLE shared_active(DWORD pid)
{
    HANDLE h=NULL;
    AcquireSRWLockShared(&clients_lock);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(leases[i].process && leases[i].pid==pid && WaitForSingleObject(leases[i].process,0)==WAIT_TIMEOUT){
            DuplicateHandle(GetCurrentProcess(),leases[i].process,GetCurrentProcess(),&h,0,FALSE,DUPLICATE_SAME_ACCESS);
            break;
        }
    }
    /* A forked helper has a distinct PID. Only accept a live clone
       from the exact leased job with the same pinned worker image. */
    if(!h){
        HANDLE child=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_DUP_HANDLE|SYNCHRONIZE,FALSE,pid);
        if(child && WaitForSingleObject(child,0)==WAIT_TIMEOUT){
            for(unsigned i=0;i<ARRAYSIZE(leases);i++){
                BOOL member=FALSE;
                WCHAR parent_path[MAX_PATH],path[MAX_PATH];
                DWORD n=MAX_PATH,m=MAX_PATH;
                HANDLE anchor=leases[i].server?leases[i].server:leases[i].process;
                if(leases[i].helpers && WaitForSingleObject(anchor,0)==WAIT_TIMEOUT &&
                   IsProcessInJob(child,leases[i].helpers,&member) && member &&
                   QueryFullProcessImageNameW(anchor,0,parent_path,&n) &&
                   QueryFullProcessImageNameW(child,0,path,&m) && !_wcsicmp(parent_path,path)){
                    h=child;
                    break;
                }
            }
        }
        if(child && !h) CloseHandle(child);
    }
    ReleaseSRWLockShared(&clients_lock);
    return h;
}

/* Only a direct clone of the leased tmux client may retain its own
   kill-on-close job. The request carries no PID, handle or pathname. */
BOOL pool_detach(HANDLE pipe)
{
    DWORD pid;
    if(!GetNamedPipeClientProcessId(pipe,&pid) || !pid) return FALSE;
    HANDLE child=shared_active(pid);
    if(!child) return FALSE;
    PROCESS_BASIC_INFORMATION info={0};
    BOOL ok=FALSE;
    if(NtQueryInformationProcess(child,ProcessBasicInformation,&info,sizeof info,NULL) ||
       info.UniqueProcessId!=pid || !info.Reserved3) goto done;
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        BOOL member=FALSE;
        if(!leases[i].process || !leases[i].tmux || leases[i].server ||
           leases[i].pid!=(ULONG_PTR)info.Reserved3 || !leases[i].helpers ||
           !leases[i].owner || WaitForSingleObject(leases[i].owner,0)!=WAIT_TIMEOUT ||
           WaitForSingleObject(leases[i].process,0)!=WAIT_TIMEOUT ||
           WaitForSingleObject(child,0)!=WAIT_TIMEOUT ||
           !IsProcessInJob(child,leases[i].helpers,&member) || !member) continue;
        ok=DuplicateHandle(GetCurrentProcess(),child,GetCurrentProcess(),&leases[i].server,
                           PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0);
        if(ok) leases[i].tmux=FALSE;
        break;
    }
    ReleaseSRWLockExclusive(&clients_lock);
done:
    CloseHandle(child);
    return ok;
}

static BOOL pin_tool(const WCHAR *name,HANDLE *image,HANDLE *module)
{
    WCHAR path[MAX_PATH];
    size_t n=wcsnlen(name,65);
    if(!n || n>=65) return FALSE;
    for(size_t i=0;i<n;i++) if(!nx_tool_char(name[i])) return FALSE;
    if(swprintf_s(path,MAX_PATH,L"%ls\\bin\\%ls.exe",session.entry[0].base,name)<0) return FALSE;
    HANDLE exe=lock_path(path,FALSE),lib=NULL;
    BOOL ok=FALSE;
    if(!exe || !verified_pe(exe,IMAGE_SUBSYSTEM_NATIVE,FALSE) ||
       swprintf_s(path,MAX_PATH,L"%ls\\bin\\%ls.nx.dll",session.entry[0].base,name)<0) goto done;
    lib=lock_path(path,FALSE);
    ok=lib && nx_valid_pair(exe,lib);
done:
    if(ok){*image=exe;*module=lib;}
    else{
        if(exe) CloseHandle(exe);
        if(lib) CloseHandle(lib);
    }
    return ok;
}

BOOL pool_alive(const Launch *);
HANDLE shared_client(HANDLE);
BOOL shared_transfer(HANDLE,BYTE *,DWORD,BOOL,DWORD);
BOOL pool_hello(BYTE *key)
{
    memcpy(key,session_key,sizeof session_key);
    return TRUE;
}

BOOL pool_lease(Launch *c,HANDLE pipe,const WCHAR *name)
{
    if(!pool_alive(c) || !shared_connected(pipe)) return FALSE;
    HANDLE peer=shared_client(pipe);
    if(!peer) return FALSE;
    HANDLE self=GetCurrentProcess(),exe=NULL,lib=NULL;
    NxLease ticket={.magic=NS_TOOL,.server=GetCurrentProcessId(),.caller=GetProcessId(peer),.pid=c->pi.dwProcessId};
    memcpy(ticket.key,session_key,sizeof ticket.key);
    BOOL ok=FALSE;
    if(!ticket.caller || !pin_tool(name,&exe,&lib)) goto done;
    /* These tools fork for hooks, helpers, recipes and pipelines. Keep the
       entire tree in the original kill-on-close job. Prompt probes and
       other tools retain their one-process limit. */
    BOOL git=!wcscmp(name,L"git") || !wcscmp(name,L"git-upload-pack") ||
             !wcscmp(name,L"git-receive-pack") || !wcscmp(name,L"git-upload-archive");
    git=git || !wcscmp(name,L"git-remote-http") || !wcscmp(name,L"git-remote-https");
    BOOL tmux=!wcscmp(name,L"tmux");
    /* man-db scans each page in a libpipeline child. These workers never
       need to add processes to their job or detach from the shell. */
    BOOL manuals=!wcscmp(name,L"mandb") || !wcscmp(name,L"lexgrog");
    BOOL helpers=git || tmux || manuals || !wcscmp(name,L"ssh") || !wcscmp(name,L"sftp") || !wcscmp(name,L"scp") ||
                 !wcscmp(name,L"make") || !wcscmp(name,L"rsync") || !wcscmp(name,L"zsh") ||
                 !wcscmp(name,L"python") || !wcscmp(name,L"python3");
    if(helpers){
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
        if(!QueryInformationJobObject(c->job,JobObjectExtendedLimitInformation,
                                      &limits,sizeof limits,NULL)) goto done;
        limits.BasicLimitInformation.ActiveProcessLimit=16;
        if(tmux || manuals){
            limits.BasicLimitInformation.LimitFlags|=JOB_OBJECT_LIMIT_JOB_MEMORY;
            limits.JobMemoryLimit=256U*1024*1024;
        }
        if(!SetInformationJobObject(c->job,JobObjectExtendedLimitInformation,
                                    &limits,sizeof limits)) goto done;
    }
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(leases[i].process || leases[i].server) continue;
        if(DuplicateHandle(self,c->pi.hProcess,self,&leases[i].process,
            PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0)){
            DWORD rights=JOB_OBJECT_QUERY|JOB_OBJECT_TERMINATE;
            /* Only this broker retains the ability to enroll a pane.
               Neither the caller nor a worker receives assignment rights. */
            if(tmux) rights|=JOB_OBJECT_ASSIGN_PROCESS;
            if(helpers &&
               (!DuplicateHandle(self,c->job,self,&leases[i].helpers,rights,FALSE,0) ||
                !DuplicateHandle(self,peer,self,&leases[i].owner,SYNCHRONIZE,FALSE,0) ||
                (!tmux && !(leases[i].owner_wait=CreateThreadpoolWait(owner_exited,&leases[i],NULL))))){
                if(leases[i].owner) CloseHandle(leases[i].owner);
                leases[i].owner=NULL;
                if(leases[i].helpers) CloseHandle(leases[i].helpers);
                leases[i].helpers=NULL;
                CloseHandle(leases[i].process);
                leases[i].process=NULL;
                break;
            }
            leases[i].pid=ticket.pid;
            leases[i].tmux=tmux;
            leases[i].image=exe;
            leases[i].module=lib;
            /* A detached tmux server deliberately outlives its client. */
            if(leases[i].owner_wait) SetThreadpoolWait(leases[i].owner_wait,leases[i].owner,NULL);
            if(!tmux){
                /* Keep the normal sweep as the fallback if resources are low. */
                leases[i].exit_wait=CreateThreadpoolWait(worker_exited,&leases[i],NULL);
                if(leases[i].exit_wait) SetThreadpoolWait(leases[i].exit_wait,leases[i].process,NULL);
            }
            exe=lib=NULL;
        }
        break;
    }
    ReleaseSRWLockExclusive(&clients_lock);
    if(exe) goto done;
    NxToolMailbox *box=(NxToolMailbox *)c->box;
    box->caller=ticket.caller;
    if(wcscpy_s(c->permit,65,name) || wcscpy_s(box->tool,65,name)) goto done;
    BYTE ack=0;
    if(!DuplicateHandle(self,c->job,peer,&ticket.job,JOB_OBJECT_QUERY|JOB_OBJECT_TERMINATE,FALSE,0) ||
       !DuplicateHandle(self,c->pi.hProcess,peer,&ticket.process,
           PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0) ||
       !DuplicateHandle(self,c->section,peer,&ticket.section,SECTION_MAP_READ|SECTION_MAP_WRITE,FALSE,0) ||
       !DuplicateHandle(self,c->release,peer,&ticket.release,EVENT_MODIFY_STATE,FALSE,0) ||
       !shared_transfer(pipe,(BYTE *)&ticket,sizeof ticket,TRUE,1000) ||
       !shared_transfer(pipe,&ack,1,FALSE,1000) || ack!=1) goto done;
    ok=TRUE;
    CloseHandle(c->pi.hProcess);
    c->pi.hProcess=NULL;
done:
    if(!ok) TerminateJobObject(c->job,125);
    if(exe) CloseHandle(exe);
    if(lib) CloseHandle(lib);
    CloseHandle(peer);
    return ok;
}
