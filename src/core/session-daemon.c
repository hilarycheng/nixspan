#include "session-daemon.h"
#include "launch-checks.h"
#include <bcrypt.h>
#include <sddl.h>
#include <stdlib.h>
#include <string.h>

enum { HELLO=1, START, READY, CLAIM, CONSUME, RETIRE };
enum { MAX_SLOTS=2, MAX_KIB=16384, MAX_HANDLES=64, LEASE_MS=5000, REQUEST_MS=1000 };

typedef struct {
    uint32_t magic,version,session[4],sequence,op,command,id,kib,handles,status,padding[3];
} Frame;
_Static_assert(sizeof(Frame)==64,"session protocol");

typedef struct {
    NxTicket ticket;
    DWORD state,kib,handles;
    ULONGLONG created;
} Reservation;

struct NxDaemon {
    HANDLE process,job,pipe,guard;
    LONG refs,closed;
    DWORD owner;
    uint32_t session[4],sequence;
    Reservation slots[MAX_SLOTS];
    OVERLAPPED io;
    Frame buffer;
    PTP_WAIT cleanup;
    BOOL pending;
};

static void free_session(NxDaemon *s)
{
    if(s->guard) CloseHandle(s->guard);
    if(s->pipe) CloseHandle(s->pipe);
    if(s->process) CloseHandle(s->process);
    if(s->job) CloseHandle(s->job);
    if(s->io.hEvent) CloseHandle(s->io.hEvent);
    if(s->cleanup) CloseThreadpoolWait(s->cleanup);
    SecureZeroMemory(s,sizeof *s);
    free(s);
}

static void CALLBACK deferred_free(PTP_CALLBACK_INSTANCE instance,void *data,PTP_WAIT wait,TP_WAIT_RESULT result)
{
    (void)instance;
    (void)wait;
    (void)result;
    free_session(data);
}

int nx_daemon_share(NxDaemon *s)
{
    if(!s || s->owner!=GetCurrentThreadId() || s->guard) return FALSE;
    s->guard=CreateMutexW(NULL,FALSE,NULL);
    return s->guard!=NULL;
}

void nx_daemon_retain(NxDaemon *s)
{
    InterlockedIncrement(&s->refs);
}

void nx_daemon_close(NxDaemon *s)
{
    if(!s) return;
    InterlockedExchange(&s->closed,1);
    nx_daemon_release(s);
}

void nx_daemon_release(NxDaemon *s)
{
    if(InterlockedDecrement(&s->refs)) return;
    if(s->pending){
        CancelIoEx(s->pipe,&s->io);
        if(s->job){CloseHandle(s->job);s->job=NULL;}
        SetThreadpoolWait(s->cleanup,s->io.hEvent,NULL);
        return;
    }
    free_session(s);
}

static NxDecision disconnect(NxDaemon *s)
{
    s->owner=0;
    if(s->job){CloseHandle(s->job);s->job=NULL;}
    return NX_CLOSED;
}

static BOOL transfer(NxDaemon *s,BOOL write,ULONGLONG deadline)
{
    DWORD used=0;
    while(used<sizeof(Frame)){
        ULONGLONG now=GetTickCount64();
        if(now>=deadline) return FALSE;
        HANDLE event=s->io.hEvent;
        if(!ResetEvent(event)) return FALSE;
        s->io=(OVERLAPPED){.hEvent=event};
        BYTE *p=(BYTE *)&s->buffer+used;
        DWORD left=(DWORD)sizeof(Frame)-used,n=0;
        BOOL ok=write?WriteFile(s->pipe,p,left,&n,&s->io):ReadFile(s->pipe,p,left,&n,&s->io);
        if(!ok){
            if(GetLastError()!=ERROR_IO_PENDING) return FALSE;
            HANDLE waits[]={s->process,event};
            s->pending=TRUE;
            if(WaitForMultipleObjects(2,waits,FALSE,(DWORD)(deadline-now))!=WAIT_OBJECT_0+1) return FALSE;
            s->pending=FALSE;
            if(!GetOverlappedResult(s->pipe,&s->io,&n,FALSE)) return FALSE;
        }
        if(!n || n>left) return FALSE;
        used+=n;
    }
    return TRUE;
}

static NxDecision exchange(NxDaemon *s,DWORD op,DWORD command,DWORD id,DWORD kib,DWORD handles,DWORD *ticket)
{
    if(!s->owner || (s->owner!=GetCurrentThreadId() && !(s->guard && op==READY && command==NX_UTILITY)))
        return NX_CLOSED;
#ifdef NX_POOL_HOST
    long long begin=life_now();
#endif
    if(s->sequence==UINT32_MAX || WaitForSingleObject(s->process,0)!=WAIT_TIMEOUT) return disconnect(s);
    Frame query={.magic=0x4453584e,.version=1,.sequence=++s->sequence,
                 .op=op,.command=command,.id=id,.kib=kib,.handles=handles};
    memcpy(query.session,s->session,sizeof query.session);
    s->buffer=query;
    ULONGLONG deadline=GetTickCount64()+(op==HELLO?4000:REQUEST_MS);
    if(!transfer(s,TRUE,deadline) || !transfer(s,FALSE,deadline)) return disconnect(s);
    Frame reply=s->buffer;
    if(reply.status==NX_GRANTED){
        if(op==START) query.id=query.sequence;
        if(op==CLAIM){
            if(!reply.id) return disconnect(s);
            query.id=reply.id;
        }
    }else if(reply.status!=NX_DENIED && !(op==CLAIM && reply.status==NX_MISS) &&
             !(op==START && reply.status==NX_BUSY)) return disconnect(s);
    query.status=reply.status;
    if(memcmp(&reply,&query,sizeof query)) return disconnect(s);
    if(ticket) *ticket=query.id;
#ifdef NX_POOL_HOST
    if(s->owner==GetCurrentThreadId() && op<ARRAYSIZE(active.ipc)) active.ipc[op]+=life_now()-begin;
#endif
    return (NxDecision)reply.status;
}

static BOOL open_channel(NxDaemon *s,HANDLE ends[2])
{
    WCHAR name[96];
    ULONG nonce[4];
    if(BCryptGenRandom(NULL,(PUCHAR)nonce,sizeof nonce,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
       swprintf_s(name,ARRAYSIZE(name),L"\\\\.\\pipe\\nixspan-%08lx%08lx%08lx%08lx",
                  nonce[0],nonce[1],nonce[2],nonce[3])<0) return FALSE;
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,FALSE};
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)",SDDL_REVISION_1,
                                                            &sa.lpSecurityDescriptor,NULL)) return FALSE;
    HANDLE pipe=CreateNamedPipeW(name,PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE|FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_REJECT_REMOTE_CLIENTS,1,4096,4096,0,&sa);
    LocalFree(sa.lpSecurityDescriptor);
    if(pipe==INVALID_HANDLE_VALUE) return FALSE;
    s->pipe=pipe;
    HANDLE client=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,
                              SECURITY_SQOS_PRESENT|SECURITY_ANONYMOUS,NULL);
    if(client==INVALID_HANDLE_VALUE) return FALSE;
    ULONG peer=0;
    HANDLE self=GetCurrentProcess();
    BOOL ok=GetNamedPipeClientProcessId(pipe,&peer) && peer==GetCurrentProcessId() &&
        DuplicateHandle(self,client,self,&ends[0],FILE_GENERIC_READ,TRUE,0) &&
        DuplicateHandle(self,client,self,&ends[1],FILE_GENERIC_WRITE,TRUE,0);
    CloseHandle(client);
    return ok;
}

static BOOL launch(NxDaemon *s)
{
    WCHAR dir[MAX_PATH],path[MAX_PATH],line[]=L"\"nixspand.exe\"";
    WCHAR env[MAX_PATH+16]=L"SystemRoot=";
    LaunchUser user={0};
    DWORD n=GetModuleFileNameW(NULL,dir,MAX_PATH);
    if(!n || n>=MAX_PATH || dir[1]!=':' || dir[2]!='\\' || !ordinary_user(&user,GetCurrentProcess(),TRUE)) return FALSE;
    WCHAR *leaf=wcsrchr(dir,L'\\');
    if(!leaf || leaf<=dir+2) return FALSE;
    *leaf=0;
    n=GetSystemWindowsDirectoryW(env+11,MAX_PATH);
    if(!n || n>=MAX_PATH || swprintf_s(path,MAX_PATH,L"%ls\\nixspand.exe",dir)<0) return FALSE;
    HANDLE folder=nx_pin(dir,TRUE);
    if(!folder) return FALSE;
    HANDLE image=nx_pin(path,FALSE),ends[2]={0};
    BOOL ok=FALSE,initialized=FALSE;
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,FALSE};
    PROCESS_INFORMATION pi={0};
    STARTUPINFOEXW si={0};
    SIZE_T bytes=0;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|
        JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    limits.ProcessMemoryLimit=16*1024*1024;
    s->job=CreateJobObjectW(NULL,NULL);
    if(!image || !s->job || !SetInformationJobObject(s->job,JobObjectExtendedLimitInformation,
       &limits,sizeof limits) || !open_channel(s,ends)) goto done;
    InitializeProcThreadAttributeList(NULL,2,0,&bytes);
    if(!bytes || bytes>65536) goto done;
    si.lpAttributeList=malloc(bytes);
    if(!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList,2,0,&bytes)) goto done;
    initialized=TRUE;
    si.StartupInfo.cb=sizeof si;
    si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput=ends[0];
    si.StartupInfo.hStdOutput=si.StartupInfo.hStdError=ends[1];
    BOOL joined=FALSE;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;RC;;;OW)",
           SDDL_REVISION_1,&sa.lpSecurityDescriptor,NULL) ||
       !UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
           ends,sizeof ends,NULL,NULL) ||
       !UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
           &s->job,sizeof s->job,NULL,NULL) ||
       !CreateProcessW(path,line,&sa,&sa,TRUE,CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT|
           EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW,env,dir,&si.StartupInfo,&pi)) goto done;
    s->process=pi.hProcess;
    if(!owned_image(&pi,path) || !ordinary_user(&user,pi.hProcess,FALSE) ||
       !IsProcessInJob(pi.hProcess,s->job,&joined) || !joined || ResumeThread(pi.hThread)!=1) goto done;
    ok=TRUE;
done:
    if(pi.hThread) CloseHandle(pi.hThread);
    if(sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
    if(initialized) DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    for(int i=0;i<2;i++) if(ends[i]) CloseHandle(ends[i]);
    if(image) CloseHandle(image);
    CloseHandle(folder);
    return ok;
}

NxDaemon *nx_daemon_open(void)
{
    NxDaemon *s=calloc(1,sizeof *s);
    if(!s) return NULL;
    s->refs=1;
    s->owner=GetCurrentThreadId();
    s->cleanup=CreateThreadpoolWait(deferred_free,s,NULL);
    s->io.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!s->cleanup || !s->io.hEvent ||
       BCryptGenRandom(NULL,(PUCHAR)s->session,sizeof s->session,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
       !launch(s) || exchange(s,HELLO,0,0,0,0,NULL)!=NX_GRANTED){
        nx_daemon_close(s);
        return NULL;
    }
    return s;
}

static BOOL known(NxCommand cmd)
{
    return cmd==NX_TRUE || cmd==NX_DATE || cmd==NX_LS;
}

static BOOL live(const Reservation *slot)
{
    return GetTickCount64()-slot->created<LEASE_MS;
}

static NxDecision reserve_locked(NxDaemon *s,NxCommand cmd,uint32_t kib,uint32_t handles,NxTicket *out)
{
    if(!s || s->owner!=GetCurrentThreadId()) return NX_CLOSED;
    if(!out || (!known(cmd) && cmd!=NX_UTILITY) || !kib || kib>MAX_KIB || !handles || handles>MAX_HANDLES) return NX_DENIED;
    if(cmd==NX_UTILITY && (kib!=NX_WORKER_KIB || handles!=NX_PARENT_HANDLES)) return NX_DENIED;
    DWORD memory=MAX_KIB-kib,left=MAX_HANDLES-handles;
    Reservation *empty=NULL;
    for(size_t i=0;i<MAX_SLOTS;i++){
        Reservation *slot=&s->slots[i];
        if(!slot->state){empty=slot;continue;}
        if(slot->state==START && (!s->guard || cmd!=NX_UTILITY || slot->ticket.command!=NX_UTILITY))
            return NX_BUSY;
        if(slot->kib>memory || slot->handles>left) return NX_BUSY;
        memory-=slot->kib;
        left-=slot->handles;
    }
    if(!empty) return NX_BUSY;
    DWORD id;
    ULONGLONG now=GetTickCount64();
    NxDecision result=exchange(s,START,cmd,0,kib,handles,&id);
    if(result!=NX_GRANTED) return result;
    *empty=(Reservation){.ticket={.command=cmd,.id=id},.state=START,.kib=kib,.handles=handles,.created=now};
    memcpy(empty->ticket.session,s->session,sizeof s->session);
    *out=empty->ticket;
    return NX_GRANTED;
}

static NxDecision claim_locked(NxDaemon *s,NxCommand cmd,NxTicket *out)
{
    if(!s || s->owner!=GetCurrentThreadId()) return NX_CLOSED;
    if(!out || !known(cmd)) return NX_DENIED;
    DWORD id;
    NxDecision result=exchange(s,CLAIM,cmd,0,0,0,&id);
    if(result!=NX_GRANTED) return result;
    for(size_t i=0;i<MAX_SLOTS;i++){
        Reservation *slot=&s->slots[i];
        if(slot->state==READY && slot->ticket.id==id &&
           (slot->ticket.command==(uint32_t)cmd ||
            (slot->ticket.command==NX_UTILITY && (cmd==NX_TRUE || cmd==NX_DATE)))){
            if(!live(slot)) return slot->ticket.command==NX_UTILITY?disconnect(s):NX_DENIED;
            slot->ticket.command=cmd;
            slot->state=CLAIM;
            *out=slot->ticket;
            return NX_GRANTED;
        }
    }
    return disconnect(s);
}

static NxDecision transition_locked(NxDaemon *s,DWORD op,const NxTicket *ticket)
{
    if(!s->owner) return NX_CLOSED;
    if(s->owner!=GetCurrentThreadId() &&
       (!s->guard || op!=READY || !ticket || ticket->command!=NX_UTILITY)) return NX_CLOSED;
    if(!ticket || !ticket->id) return NX_DENIED;
    for(size_t i=0;i<MAX_SLOTS;i++){
        Reservation *slot=&s->slots[i];
        if(!slot->state || memcmp(&slot->ticket,ticket,sizeof *ticket)) continue;
        if(op!=RETIRE && (slot->state!=(op==READY?START:CLAIM) || !live(slot))) return NX_DENIED;
        NxDecision result=exchange(s,op,ticket->command,ticket->id,0,0,NULL);
        if(result!=NX_GRANTED) return result;
        if(op!=RETIRE && !live(slot)) return disconnect(s);
        if(op==READY) slot->state=READY;
        else *slot=(Reservation){0};
        return NX_GRANTED;
    }
    return NX_DENIED;
}

static BOOL lock_channel(NxDaemon *s)
{
    if(!s) return FALSE;
    if(!s->guard) return TRUE;
    DWORD status=WaitForSingleObject(s->guard,REQUEST_MS+250);
    if(status==WAIT_ABANDONED){
        disconnect(s);
        ReleaseMutex(s->guard);
        return FALSE;
    }
    if(status!=WAIT_OBJECT_0) return FALSE;
    if(!InterlockedCompareExchange(&s->closed,0,0)) return TRUE;
    ReleaseMutex(s->guard);
    return FALSE;
}

static NxDecision unlock_channel(NxDaemon *s,NxDecision result)
{
    if(s->guard) ReleaseMutex(s->guard);
    return result;
}

NxDecision nx_reserve(NxDaemon *s,NxCommand cmd,uint32_t kib,uint32_t handles,NxTicket *out)
{
    if(!lock_channel(s)) return NX_CLOSED;
    return unlock_channel(s,reserve_locked(s,cmd,kib,handles,out));
}

NxDecision nx_claim(NxDaemon *s,NxCommand cmd,NxTicket *out)
{
    if(!lock_channel(s)) return NX_CLOSED;
    return unlock_channel(s,claim_locked(s,cmd,out));
}

static NxDecision transition(NxDaemon *s,DWORD op,const NxTicket *ticket)
{
    if(!lock_channel(s)) return NX_CLOSED;
    return unlock_channel(s,transition_locked(s,op,ticket));
}

NxDecision nx_ready(NxDaemon *s,const NxTicket *ticket)
{
    return transition(s,READY,ticket);
}

NxDecision nx_consume(NxDaemon *s,const NxTicket *ticket)
{
    return transition(s,CONSUME,ticket);
}

NxDecision nx_retire(NxDaemon *s,const NxTicket *ticket)
{
    return transition(s,RETIRE,ticket);
}
