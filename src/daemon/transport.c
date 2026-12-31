#include <windows.h>
#include <winternl.h>
#include <sddl.h>
#include <stdio.h>
#include "core/tool.h"
#ifndef NX_POOL_CLIENT
HANDLE shared_active(DWORD);
BOOL pool_services(void);
#endif
#include "core/launch-checks.h"

static WCHAR name[156],image[MAX_PATH];
static LaunchUser user;
static LUID login;
static HANDLE shutdown_event;
static SECURITY_ATTRIBUTES pipe_acl;

static BOOL authenticated(HANDLE proc,LUID *id)
{
    HANDLE token;
    if(!OpenProcessToken(proc,TOKEN_QUERY,&token)) return FALSE;
    TOKEN_STATISTICS stats;
    DWORD size;
    BOOL ok=GetTokenInformation(token,TokenStatistics,&stats,sizeof stats,&size);
    if(ok) *id=stats.AuthenticationId;
    CloseHandle(token);
    return ok;
}

static BOOL sibling(const WCHAR *path,const WCHAR *name)
{
    const WCHAR *leaf=wcsrchr(path,L'\\');
    const WCHAR *base=wcsrchr(image,L'\\');
    return leaf && base && leaf-path==base-image && !_wcsnicmp(path,image,(size_t)(base-image)) &&
           !_wcsicmp(leaf,name);
}

static BOOL launcher(const WCHAR *path)
{
    return sibling(path,L"\\fish.exe") || sibling(path,L"\\bash.exe");
}

#ifndef NX_POOL_CLIENT
static BOOL shell_worker(HANDLE);
#endif

static int identify_peer(HANDLE pipe,BOOL server,HANDLE *shell)
{
    ULONG pid=0;
    if(!(server?GetNamedPipeClientProcessId(pipe,&pid):GetNamedPipeServerProcessId(pipe,&pid)) ||
       !pid || pid==GetCurrentProcessId()) return FALSE;
#ifndef NX_POOL_CLIENT
    if(server){
        HANDLE active=shared_active(pid);
        if(active){CloseHandle(active);return 3;}
    }
#endif
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
    if(!process) return FALSE;
    WCHAR path[MAX_PATH];
    DWORD n=MAX_PATH;
    LUID other;
    int role=0;
    if(QueryFullProcessImageNameW(process,0,path,&n)){
        if(!_wcsicmp(image,path)) role=1;
        else if(server && launcher(path)) role=2;
#ifndef NX_POOL_CLIENT
        else if(server && sibling(path,L"\\nxworker.exe") && shell_worker(process)) role=4;
#endif
    }
    BOOL ok=role &&
            ordinary_user(&user,process,FALSE) && authenticated(process,&other) &&
            !memcmp(&other,&login,sizeof login) && WaitForSingleObject(process,0)==WAIT_TIMEOUT;
    if(ok && role==2 && shell) *shell=process;
    else CloseHandle(process);
    return ok?role:0;
}

static int peer(HANDLE pipe,BOOL server){return identify_peer(pipe,server,NULL);}

#ifndef NX_POOL_CLIENT
typedef struct Shell {
    HANDLE process;
    struct Shell *next;
} Shell;

static SRWLOCK shells_lock=SRWLOCK_INIT;
static Shell *shells;
static BOOL managed;

/* A standalone interpreter is not a leased worker. Allow claims only
   from a live launcher and its Native descendants, never a new HELLO.
   Fork and exec wrappers can add intermediate worker processes. */
static BOOL shell_worker(HANDLE process)
{
    HANDLE current=process;
    BOOL ok=FALSE;
    for(unsigned depth=0;depth<TTY_MEMBERS;depth++){
        PROCESS_BASIC_INFORMATION info;
        if(NtQueryInformationProcess(current,ProcessBasicInformation,&info,sizeof info,NULL)) break;
        DWORD pid=(DWORD)(ULONG_PTR)info.Reserved3;
        if(!pid || pid==GetCurrentProcessId()) break;
        HANDLE parent=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
        if(!parent) break;
        if(current!=process) CloseHandle(current);
        current=parent;
        WCHAR path[MAX_PATH];
        DWORD size=MAX_PATH;
        if(!QueryFullProcessImageNameW(current,0,path,&size) ||
           WaitForSingleObject(current,0)!=WAIT_TIMEOUT) break;
        if(sibling(path,L"\\nxworker.exe")) continue;
        if(!launcher(path)) break;
        if(!managed) ok=TRUE;
        else{
            AcquireSRWLockShared(&shells_lock);
            for(Shell *s=shells;s;s=s->next){
                if(GetProcessId(s->process)==pid && WaitForSingleObject(s->process,0)==WAIT_TIMEOUT){
                    ok=TRUE;
                    break;
                }
            }
            ReleaseSRWLockShared(&shells_lock);
        }
        break;
    }
    if(current!=process) CloseHandle(current);
    return ok;
}

/* Keep the verified process handle to prevent confusion from PID reuse. */
BOOL shared_register(HANDLE pipe)
{
    if(!managed) return TRUE;
    HANDLE process=NULL;
    if(identify_peer(pipe,TRUE,&process)!=2) return FALSE;
    AcquireSRWLockExclusive(&shells_lock);
    BOOL ok=WaitForSingleObject(shutdown_event,0)==WAIT_TIMEOUT &&
            WaitForSingleObject(process,0)==WAIT_TIMEOUT;
    if(ok){
        Shell *s=shells;
        while(s && (GetProcessId(s->process)!=GetProcessId(process) ||
                    WaitForSingleObject(s->process,0)!=WAIT_TIMEOUT)) s=s->next;
        if(!s){
            s=HeapAlloc(GetProcessHeap(),0,sizeof *s);
            if(s){
                *s=(Shell){process,shells};
                shells=s;
                process=NULL;
            }else ok=FALSE;
        }
    }
    ReleaseSRWLockExclusive(&shells_lock);
    if(process) CloseHandle(process);
    return ok;
}

static void reap_shells(BOOL all)
{
    Shell **link=&shells;
    while(*link){
        Shell *s=*link;
        if(!all && WaitForSingleObject(s->process,0)==WAIT_TIMEOUT){
            link=&s->next;
            continue;
        }
        *link=s->next;
        CloseHandle(s->process);
        HeapFree(GetProcessHeap(),0,s);
    }
}

void shared_watch(void)
{
    /* Reclaim the pool even if the first shell exits before registration. */
    ULONGLONG start=GetTickCount64();
    while(WaitForSingleObject(shutdown_event,100)==WAIT_TIMEOUT){
        AcquireSRWLockExclusive(&shells_lock);
        BOOL started=shells!=NULL;
        reap_shells(FALSE);
        if(!shells && (started || GetTickCount64()-start>=5000) && !pool_services())
            SetEvent(shutdown_event);
        ReleaseSRWLockExclusive(&shells_lock);
    }
}
#endif

static BOOL WINAPI console_stop(DWORD event)
{
    if(event!=CTRL_C_EVENT && event!=CTRL_BREAK_EVENT) return FALSE;
    SetEvent(shutdown_event);
    return TRUE;
}

BOOL shared_init(BOOL server,BOOL session)
{
    if(server && !SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return FALSE;
    if(!ordinary_user(&user,GetCurrentProcess(),TRUE) || !authenticated(GetCurrentProcess(),&login)) return FALSE;
    DWORD len=GetModuleFileNameW(NULL,image,MAX_PATH);
    if(!len || len>=MAX_PATH) return FALSE;
    WCHAR *leaf=wcsrchr(image,L'\\');
    if(!leaf) return FALSE;
#ifdef NX_POOL_CLIENT
    size_t prefix=(size_t)(leaf-image);
    if(server || session || !launcher(image) || wcscpy_s(leaf,MAX_PATH-prefix,L"\\nxpool.exe")) return FALSE;
#else
    if(_wcsicmp(leaf,L"\\nxpool.exe")) return FALSE;
    managed=session;
#endif
    HANDLE pinned=nx_pin(image,FALSE);
    if(!pinned) return FALSE;
    BY_HANDLE_FILE_INFORMATION file;
    BOOL ok=GetFileInformationByHandle(pinned,&file);
    CloseHandle(pinned);
    if(!ok || swprintf_s(name,ARRAYSIZE(name),
       L"\\\\.\\pipe\\nixspan-pool-v2-%08lx%08lx-%08lx%08lx%08lx",login.HighPart,login.LowPart,
       file.dwVolumeSerialNumber,file.nFileIndexHigh,file.nFileIndexLow)<0) return FALSE;
#ifdef NX_POOL_CLIENT
    if(!server) return TRUE;
#endif
    PSECURITY_DESCRIPTOR acl_process=NULL;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
       L"D:P(A;;GA;;;SY)(A;;0x00121000;;;OW)",SDDL_REVISION_1,&acl_process,NULL)) return FALSE;
    ok=SetKernelObjectSecurity(GetCurrentProcess(),DACL_SECURITY_INFORMATION,acl_process);
    LocalFree(acl_process);
    if(!ok || !server) return ok;
    shutdown_event=CreateEventW(NULL,TRUE,FALSE,NULL);
    WCHAR acl[256],*sid=NULL;
    if(!shutdown_event || !SetConsoleCtrlHandler(console_stop,TRUE) || !ConvertSidToStringSidW(user.user,&sid)) return FALSE;
    pipe_acl.nLength=sizeof pipe_acl;
    ok=swprintf_s(acl,ARRAYSIZE(acl),L"D:P(A;;GA;;;%ls)",sid)>0 &&
        ConvertStringSecurityDescriptorToSecurityDescriptorW(acl,SDDL_REVISION_1,
        &pipe_acl.lpSecurityDescriptor,NULL);
    LocalFree(sid);
    return ok;
}

void shared_shutdown(void){SetEvent(shutdown_event);}

void shared_finish(void)
{
#ifndef NX_POOL_CLIENT
    reap_shells(TRUE);
#endif
    SetConsoleCtrlHandler(console_stop,FALSE);
    if(pipe_acl.lpSecurityDescriptor) LocalFree(pipe_acl.lpSecurityDescriptor);
    if(shutdown_event) CloseHandle(shutdown_event);
}

HANDLE shared_listener(BOOL first)
{
    HANDLE pipe=CreateNamedPipeW(name,PIPE_ACCESS_DUPLEX|FILE_FLAG_OVERLAPPED|
        (first?FILE_FLAG_FIRST_PIPE_INSTANCE:0),PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|
        PIPE_REJECT_REMOTE_CLIENTS,20,8192,8192,100,&pipe_acl);
    return pipe==INVALID_HANDLE_VALUE?NULL:pipe;
}

static BOOL complete(HANDLE pipe,OVERLAPPED *io,DWORD timeout,DWORD *n)
{
    HANDLE events[]={io->hEvent,shutdown_event};
    DWORD status=WaitForMultipleObjects(shutdown_event?2:1,events,FALSE,timeout);
    if(status==WAIT_OBJECT_0) return GetOverlappedResult(pipe,io,n,FALSE);
    DWORD error=status==WAIT_FAILED?GetLastError():status==WAIT_TIMEOUT?ERROR_TIMEOUT:ERROR_OPERATION_ABORTED;
    CancelIoEx(pipe,io);
    GetOverlappedResult(pipe,io,n,TRUE);
    SetLastError(error);
    return FALSE;
}

int shared_accept(HANDLE pipe)
{
    if(WaitForSingleObject(shutdown_event,0)!=WAIT_TIMEOUT) return -1;
    OVERLAPPED io={0};
    io.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!io.hEvent) return -1;
    DWORD n;
    BOOL ok=ConnectNamedPipe(pipe,&io);
    if(!ok){
        DWORD error=GetLastError();
        ok=error==ERROR_PIPE_CONNECTED ||
           (error==ERROR_IO_PENDING && complete(pipe,&io,INFINITE,&n));
    }
    CloseHandle(io.hEvent);
    int role=ok?peer(pipe,TRUE):0;
    if(role) return role;
    DisconnectNamedPipe(pipe);
    return WaitForSingleObject(shutdown_event,0)==WAIT_TIMEOUT?0:-1;
}

void shared_disconnect(HANDLE pipe){DisconnectNamedPipe(pipe);}
void shared_close(HANDLE pipe){CloseHandle(pipe);}

HANDLE shared_connect(void)
{
    HANDLE pipe=CreateFileW(name,GENERIC_READ|FILE_WRITE_DATA|FILE_WRITE_ATTRIBUTES,0,NULL,OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,NULL);
    if(pipe==INVALID_HANDLE_VALUE) return NULL;
    DWORD mode=PIPE_READMODE_MESSAGE;
    BOOL trusted=peer(pipe,FALSE);
    if(!trusted || !SetNamedPipeHandleState(pipe,&mode,NULL,NULL)){
        DWORD error=trusted?GetLastError():ERROR_ACCESS_DENIED;
        CloseHandle(pipe);
        SetLastError(error);
        return NULL;
    }
    return pipe;
}

BOOL shared_transfer(HANDLE pipe,BYTE *data,DWORD size,BOOL write,DWORD timeout)
{
    if(!data || !size || size>4112) return FALSE;
    OVERLAPPED io={0};
    io.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!io.hEvent) return FALSE;
    DWORD n=0;
    BOOL ok=write?WriteFile(pipe,data,size,&n,&io):ReadFile(pipe,data,size,&n,&io);
    if(!ok && GetLastError()==ERROR_IO_PENDING) ok=complete(pipe,&io,timeout,&n);
    DWORD error=ok?ERROR_INVALID_DATA:GetLastError();
    CloseHandle(io.hEvent);
    if(!ok || n!=size) SetLastError(error);
    return ok && n==size;
}

BOOL shared_connected(HANDLE pipe)
{
    DWORD pending;
    return WaitForSingleObject(shutdown_event,0)==WAIT_TIMEOUT &&
           PeekNamedPipe(pipe,NULL,0,NULL,&pending,NULL) && !pending;
}

#ifndef NX_POOL_CLIENT
HANDLE shared_client(HANDLE pipe)
{
    ULONG pid=0;
    if(!GetNamedPipeClientProcessId(pipe,&pid) || !pid || pid==GetCurrentProcessId()) return NULL;
    HANDLE proc=shared_active(pid);
    if(proc) return proc;
    int role=peer(pipe,TRUE);
    if(role!=2 && role!=4) return NULL;
    proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_DUP_HANDLE|SYNCHRONIZE,FALSE,pid);
    if(!proc) return NULL;
    if(WaitForSingleObject(proc,0)==WAIT_TIMEOUT && peer(pipe,TRUE)==role) return proc;
    CloseHandle(proc);
    return NULL;
}
#else
static HANDLE connect_pool(void)
{
    for(unsigned i=0;;i++){
        HANDLE port=shared_connect();
        if(port || GetLastError()!=ERROR_PIPE_BUSY || i==49) return port;
        Sleep(2);
    }
}

static BOOL start_pool(const WCHAR *root)
{
    WCHAR command[MAX_PATH+24],windows[MAX_PATH],env[2*MAX_PATH+40]={0};
    DWORD n=GetWindowsDirectoryW(windows,MAX_PATH);
    if(!n || n>=MAX_PATH ||
       swprintf_s(command,ARRAYSIZE(command),L"\"%ls\" session 16",image)<0) return FALSE;
    int len=swprintf_s(env,ARRAYSIZE(env),L"SystemRoot=%ls",windows);
    if(len<0 || swprintf_s(env+len+1,ARRAYSIZE(env)-len-2,L"WINDIR=%ls",windows)<0) return FALSE;
    HANDLE pin=nx_pin(image,FALSE);
    if(!pin) return FALSE;
    STARTUPINFOW si={.cb=sizeof si};
    PROCESS_INFORMATION child={0};
    BOOL ok=CreateProcessW(image,command,NULL,NULL,FALSE,CREATE_NO_WINDOW|CREATE_UNICODE_ENVIRONMENT,
                           env,root,&si,&child);
    DWORD error=GetLastError();
    CloseHandle(pin);
    if(!ok){SetLastError(error);return FALSE;}
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return TRUE;
}

static BOOL session_hello(const WCHAR *root,NxEndpoint *ep)
{
    BYTE hello[536]={'N','X','P','1',NX_HELLO,1};
    if(swprintf_s(ep->pipe,ARRAYSIZE(ep->pipe),L"\\Device\\NamedPipe\\%ls",name+9)<0) return FALSE;
    ULONGLONG start=GetTickCount64();
    BOOL launched=FALSE;
    do{
        HANDLE pipe=shared_connect();
        if(pipe){
            BYTE ack=1;
            BOOL ok=GetNamedPipeServerProcessId(pipe,&ep->server) && ep->server &&
                shared_transfer(pipe,hello,sizeof hello,TRUE,1000) &&
                shared_transfer(pipe,ep->key,sizeof ep->key,FALSE,3500) &&
                shared_transfer(pipe,&ack,1,TRUE,1000);
            CloseHandle(pipe);
            if(ok) return TRUE;
        }else if(!launched && GetLastError()==ERROR_FILE_NOT_FOUND){
            if(!start_pool(root)) return FALSE;
            /* The loader can block longer than the connection budget.
               Give the new server its own window to accept a client. */
            start=GetTickCount64();
            launched=TRUE;
        }
        /* The previous pool may still be closing its pipe. */
        Sleep(10);
    }while(GetTickCount64()-start<5000);
    SetLastError(ERROR_TIMEOUT);
    return FALSE;
}

BOOL nx_session_start(const WCHAR *root,NxEndpoint *ep)
{
    return shared_init(FALSE,FALSE) && session_hello(root,ep);
}

/* Re-register before issuing a claim. Never replay a launch after handoff. */
HANDLE nx_session_connect(const WCHAR *root,NxEndpoint *ep)
{
    for(int attempt=0;attempt<2;attempt++){
        HANDLE pipe=connect_pool();
        if(pipe){
            ULONG server=0;
            BOOL known=GetNamedPipeServerProcessId(pipe,&server);
            if(known && server && server==ep->server) return pipe;
            CloseHandle(pipe);
            if(!known || !server){SetLastError(ERROR_ACCESS_DENIED);return NULL;}
        }else if(GetLastError()!=ERROR_FILE_NOT_FOUND) return NULL;
        if(attempt) break;
        NxEndpoint fresh={0};
        if(!session_hello(root,&fresh)) return NULL;
        if(GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
            fprintf(stderr,"pool-reconnect old=%lu new=%lu\n",ep->server,fresh.server);
        *ep=fresh;
    }
    SetLastError(ERROR_PIPE_NOT_CONNECTED);
    return NULL;
}
#endif
