#include "core/tool-pair.h"

static SRWLOCK clients_lock=SRWLOCK_INIT;
static struct { HANDLE process,image,module,helpers,owner; DWORD pid; } leases[64];
static BYTE session_key[NX_KEY];

static void sweep(BOOL all)
{
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(!leases[i].process) continue;
        if(!all && WaitForSingleObject(leases[i].process,0)!=WAIT_OBJECT_0){
            if(!leases[i].owner || WaitForSingleObject(leases[i].owner,0)==WAIT_TIMEOUT) continue;
            /* The caller died. Our membership check must not keep its job alive. */
            TerminateJobObject(leases[i].helpers,125);
        }
        if(leases[i].owner) CloseHandle(leases[i].owner);
        leases[i].owner=NULL;
        CloseHandle(leases[i].process);
        CloseHandle(leases[i].image);
        CloseHandle(leases[i].module);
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
    for(unsigned i=0;i<ARRAYSIZE(leases);i++) if(leases[i].process) count++;
    ReleaseSRWLockExclusive(&clients_lock);
    return count;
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
                if(leases[i].helpers && WaitForSingleObject(leases[i].process,0)==WAIT_TIMEOUT &&
                   IsProcessInJob(child,leases[i].helpers,&member) && member &&
                   QueryFullProcessImageNameW(leases[i].process,0,parent_path,&n) &&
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
    BOOL helpers=git || !wcscmp(name,L"ssh") || !wcscmp(name,L"sftp") || !wcscmp(name,L"scp") ||
                 !wcscmp(name,L"make") || !wcscmp(name,L"rsync") || !wcscmp(name,L"zsh");
    if(helpers){
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
        if(!QueryInformationJobObject(c->job,JobObjectExtendedLimitInformation,
                                      &limits,sizeof limits,NULL)) goto done;
        limits.BasicLimitInformation.ActiveProcessLimit=16;
        if(!SetInformationJobObject(c->job,JobObjectExtendedLimitInformation,
                                    &limits,sizeof limits)) goto done;
    }
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(leases[i].process) continue;
        if(DuplicateHandle(self,c->pi.hProcess,self,&leases[i].process,
            PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0)){
            if(helpers &&
               (!DuplicateHandle(self,c->job,self,&leases[i].helpers,JOB_OBJECT_QUERY|JOB_OBJECT_TERMINATE,FALSE,0) ||
                !DuplicateHandle(self,peer,self,&leases[i].owner,SYNCHRONIZE,FALSE,0))){
                if(leases[i].helpers) CloseHandle(leases[i].helpers);
                leases[i].helpers=NULL;
                CloseHandle(leases[i].process);
                leases[i].process=NULL;
                break;
            }
            leases[i].pid=ticket.pid;
            leases[i].image=exe;
            leases[i].module=lib;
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
