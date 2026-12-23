/* Optional local client transport for the Native shell. Keep admission,
   process lifetime and pending I/O in the console's existing wait loop. */
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <stddef.h>
#include <stdlib.h>
#include <wchar.h>
#include "nt-client.h"
#include "client-host.h"
#include "console-path.h"

enum { ACCEPT=1, PROVE, RECEIVE, RUNNING, REPLY, DELIVERED };
_Static_assert(3+CLIENT_WAITS<=MAXIMUM_WAIT_OBJECTS,"client wait set");
typedef struct {
    HANDLE pipe,peer;
    OVERLAPPED io;
    BOOL pending;
    unsigned state,tool;
    ClientRequest *request;
    Launch *client;
    DWORD code;
} Slot;
struct ClientHost {
    HANDLE job,streams[3];
    ULONG allowed;
    WCHAR pipe[80],base[MAX_PATH],root[MAX_PATH],system[MAX_PATH];
    WCHAR env[2*MAX_PATH+64];
    PSECURITY_DESCRIPTOR acl;
    ClientKey key;
    Slot slots[CLIENT_SLOTS];
};

static void clear_slot(Slot *s)
{
    if(s->pipe){
        /* No OVERLAPPED, request or reply storage may outlive its operation. */
        if(s->pending){
            DWORD size;
            CancelIoEx(s->pipe,&s->io);
            GetOverlappedResult(s->pipe,&s->io,&size,TRUE);
        }
        CloseHandle(s->pipe);
    }
    if(s->io.hEvent) CloseHandle(s->io.hEvent);
    if(s->peer) CloseHandle(s->peer);
    if(s->client) ns_release(s->client);
    free(s->request);
    *s=(Slot){0};
}

void client_host_close(ClientHost *host)
{
    for(unsigned i=0;i<CLIENT_SLOTS;i++) clear_slot(&host->slots[i]);
    if(host->acl) LocalFree(host->acl);
    free(host);
}

static BOOL listen_local(ClientHost *host)
{
    Slot *s=NULL;
    BOOL first=TRUE;
    for(unsigned i=0;i<CLIENT_SLOTS;i++){
        if(host->slots[i].state==ACCEPT) return TRUE;
        if(!host->slots[i].pipe) s=&host->slots[i];
        else first=FALSE;
    }
    if(!s) return TRUE; /* Admission resumes when an existing adapter exits. */
    SECURITY_ATTRIBUTES sa={sizeof sa,host->acl,FALSE};
    DWORD flags=PIPE_ACCESS_DUPLEX|FILE_FLAG_OVERLAPPED;
    if(first) flags|=FILE_FLAG_FIRST_PIPE_INSTANCE;
    HANDLE h=CreateNamedPipeW(host->pipe,flags,PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|
                             PIPE_REJECT_REMOTE_CLIENTS,CLIENT_SLOTS,sizeof host->key.proof,4096,1000,&sa);
    if(h==INVALID_HANDLE_VALUE) return FALSE;
    s->pipe=h;
    s->io.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!s->io.hEvent) return FALSE;
    s->state=ACCEPT;
    if(ConnectNamedPipe(h,&s->io)) return SetEvent(s->io.hEvent);
    DWORD error=GetLastError();
    s->pending=error==ERROR_IO_PENDING;
    return s->pending || (error==ERROR_PIPE_CONNECTED && SetEvent(s->io.hEvent));
}

BOOL client_host_key(ClientKey *key)
{
    return BCryptGenRandom(NULL,(BYTE *)key,sizeof *key,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0 &&
           client_enabled(key);
}

ClientHost *client_host_open(HANDLE job,ULONG allowed,HANDLE streams[3],const ClientKey *key)
{
    if(!key || !client_enabled(key)) return NULL;
    ClientHost *host=calloc(1,sizeof *host);
    if(!host) return NULL;
    host->job=job;
    host->allowed=allowed;
    for(unsigned i=0;i<3;i++) host->streams[i]=streams[i];
    DWORD n=GetModuleFileNameW(NULL,host->base,MAX_PATH);
    if(!n || n>=MAX_PATH) goto fail;
    WCHAR *leaf=wcsrchr(host->base,L'\\');
    if(!leaf || (size_t)(leaf-host->base)+ARRAYSIZE(L"\\ports\\telnet.exe")>MAX_PATH) goto fail;
    *leaf=0;
#ifdef NX_POOL_CLIENT
    leaf=wcsrchr(host->base,L'\\');
    if(!leaf || _wcsicmp(leaf,L"\\bin")) goto fail;
    *leaf=0;
#endif
    n=GetCurrentDirectoryW(MAX_PATH,host->root);
    if(n<3 || n>=MAX_PATH || host->root[1]!=':' || host->root[2]!='\\') goto fail;
    n=GetSystemDirectoryW(host->system,MAX_PATH);
    if(!n || n>MAX_PATH-ARRAYSIZE(L"\\curl.exe")) goto fail;
    WCHAR windows[MAX_PATH];
    n=GetWindowsDirectoryW(windows,MAX_PATH);
    if(!n || n>=MAX_PATH ||
       swprintf_s(host->env,ARRAYSIZE(host->env),L"LANG=C.UTF-8%lcPATH=%ls%lcSystemRoot=%ls%lcTERM=xterm-256color",
                  0,host->system,0,windows,0)<0) goto fail;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
           L"D:P(A;;GA;;;OW)",SDDL_REVISION_1,&host->acl,NULL)) goto fail;
    host->key=*key;
    wcscpy_s(host->pipe,ARRAYSIZE(host->pipe),L"\\\\.\\pipe\\NixSpan-");
    client_suffix(host->pipe+wcslen(host->pipe),key);
    if(listen_local(host)) return host;
fail:
    client_host_close(host);
    return NULL;
}

/* Only the kernel identifies the connecting process. Retain that exact
   handle through cancellation. A PID or path in a packet grants no rights. */
static BOOL admit(const ClientHost *host,Slot *s)
{
    ULONG pid=0;
    BOOL member=FALSE;
    LaunchUser identity={0};
    WCHAR path[MAX_PATH],expected[MAX_PATH];
    DWORD size=MAX_PATH;
    if(!GetNamedPipeClientProcessId(s->pipe,&pid) || !pid || pid==GetCurrentProcessId()) return FALSE;
    s->peer=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_DUP_HANDLE|SYNCHRONIZE,FALSE,pid);
    if(!s->peer || GetProcessId(s->peer)!=pid || !IsProcessInJob(s->peer,host->job,&member) || !member ||
       !ordinary_user(&identity,GetCurrentProcess(),TRUE) || !ordinary_user(&identity,s->peer,FALSE) ||
       !QueryFullProcessImageNameW(s->peer,0,path,&size)) return FALSE;
#ifdef NX_POOL_CLIENT
    /* Only the installed interpreters in this job may send a PE request.
       Existing adapter identities remain bound to their own fixed tools. */
    const WCHAR *runners[]={L"bash-native",L"env"};
    for(unsigned i=0;i<ARRAYSIZE(runners);i++){
        if(swprintf_s(expected,MAX_PATH,L"%ls\\bin\\%ls.exe",host->base,runners[i])<0) return FALSE;
        if(!_wcsicmp(path,expected)){
            s->tool=ARRAYSIZE(client_names);
            return ns_native_adapter(expected) && WaitForSingleObject(s->peer,0)==WAIT_TIMEOUT;
        }
    }
#endif
    for(unsigned i=0;i<ARRAYSIZE(client_names);i++){
        if(swprintf_s(expected,MAX_PATH,L"%ls\\bin\\%ls.exe",host->base,client_names[i].leaf)<0) return FALSE;
        if(CompareStringOrdinal(expected,-1,path,-1,TRUE)==CSTR_EQUAL){
            s->tool=i;
            return ns_native_adapter(expected) && WaitForSingleObject(s->peer,0)==WAIT_TIMEOUT;
        }
    }
    return FALSE;
}

static BOOL working_directory(const ClientHost *host,const WCHAR *cwd)
{
    WCHAR full[MAX_PATH];
    size_t root=wcslen(host->root),n=wcsnlen(cwd,CLIENT_PATH);
    if(n<root || n>=CLIENT_PATH || (cwd[0]|32)!=(host->root[0]|32) ||
       wcsncmp(cwd+1,host->root+1,root-1) || (n>root && root>3 && cwd[root]!='\\') ||
       wcspbrk(cwd+2,L":/")) return FALSE;
    return GetFullPathNameW(cwd,MAX_PATH,full,NULL)==n && !wcscmp(full,cwd);
}

/* Check the entire wire format before opening a file or duplicating a
   handle. The last WCHAR must be the only terminator in the command. */
BOOL client_host_request(const ClientHost *host,unsigned tool,const ClientRequest *r,DWORD bytes)
{
    size_t base=offsetof(ClientRequest,line);
    if(!r || tool>ARRAYSIZE(client_names) || bytes<base || !working_directory(host,r->cwd)) return FALSE;
    if(tool==ARRAYSIZE(client_names)){
        if(bytes!=sizeof *r || !r->image[0] || !r->line[0] ||
           wcsnlen(r->image,CLIENT_PATH)==CLIENT_PATH || wcsnlen(r->line,CLIENT_UNITS)==CLIENT_UNITS)
            return FALSE;
        size_t off=0;
        while(off<CLIENT_UNITS && r->environment[off]){
            size_t len=wcsnlen(r->environment+off,CLIENT_UNITS-off);
            if(len>=CLIENT_UNITS-off || !wcschr(r->environment+off,'=')) return FALSE;
            off+=len+1;
        }
        if(off>=CLIENT_UNITS) return FALSE;
    }else{
        if(bytes<base+sizeof(WCHAR) ||
           bytes>base+sizeof r->line || bytes%sizeof(WCHAR)) return FALSE;
        size_t units=(bytes-base)/sizeof(WCHAR)-1;
        const WCHAR *leaf=client_names[tool].leaf;
        size_t n=wcslen(leaf);
        if(units<n+2 || wcsnlen(r->line,units+1)!=units || r->line[0]!='"' ||
           wcsncmp(leaf,r->line+1,n) || r->line[n+1]!='"' ||
           (r->line[n+2] && r->line[n+2]!=' ')) return FALSE;
    }
    for(unsigned i=0;i<3;i++){
        ULONG k=r->kind[i];
        if(k!=CLIENT_NUL && (!k || k>NS_STREAM_ERR ||
           ((!i)!=(k==NS_INPUT || k==NS_READER || k==NS_READ_FILE || k==NS_STREAM_IN)))) return FALSE;
        if(k>NS_ERROR && k<NS_STREAM_IN){
            LONG_PTR h=(LONG_PTR)r->streams[i];
            if(h<=0 || (h&3)) return FALSE;
        }else if(r->streams[i]) return FALSE;
        else if(k<=NS_ERROR && !(host->allowed&(1u<<k))) return FALSE;
        else if(k>=NS_STREAM_IN && k<=NS_STREAM_ERR && !host->streams[k-NS_STREAM_IN]) return FALSE;
    }
    return TRUE;
}

static BOOL stream(const ClientHost *host,Slot *s,unsigned index,HANDLE *out)
{
    ClientRequest *r=s->request;
    ULONG k=r->kind[index];
    HANDLE source=r->streams[index],owner=s->peer;
    if(k==CLIENT_NUL){
        HANDLE nul=CreateFileW(L"NUL",index?GENERIC_WRITE:GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                               NULL,OPEN_EXISTING,0,NULL);
        if(nul==INVALID_HANDLE_VALUE) return FALSE;
        r->kind[index]=index?NS_WRITE_FILE:NS_READ_FILE;
        *out=nul;
        return TRUE;
    }
    if(k<=NS_ERROR || k>=NS_STREAM_IN){
        owner=GetCurrentProcess();
        if(k<=NS_ERROR){
            source=GetStdHandle(k==NS_INPUT?STD_INPUT_HANDLE:k==NS_OUTPUT?STD_OUTPUT_HANDLE:STD_ERROR_HANDLE);
        }else{
            source=host->streams[k-NS_STREAM_IN];
            if(source && GetFileType(source)==FILE_TYPE_CHAR) r->kind[index]=index?NS_WRITE_FILE:NS_READ_FILE;
            else r->kind[index]=NS_STREAM_IN+index;
        }
    }
    if((LONG_PTR)source<=0 || ((ULONG_PTR)source&3) ||
       !DuplicateHandle(owner,source,GetCurrentProcess(),out,0,FALSE,DUPLICATE_SAME_ACCESS)) return FALSE;
    if(owner==GetCurrentProcess()) return TRUE;
    /* Reject control handles, directories and wrong-direction descriptors.
       Never ask for rights beyond the source's actual granted access. */
    PUBLIC_OBJECT_BASIC_INFORMATION info;
    if(NtQueryObject(*out,ObjectBasicInformation,&info,sizeof info,NULL)<0) return FALSE;
    ULONG need=!index?FILE_READ_DATA:k==NS_APPEND_FILE?FILE_APPEND_DATA:FILE_WRITE_DATA;
    if(!(info.GrantedAccess&need) ||
       (info.GrantedAccess&(index?FILE_READ_DATA:FILE_WRITE_DATA|FILE_APPEND_DATA))) return FALSE;
    if(k==NS_READER || k==NS_WRITER) return GetFileType(*out)==FILE_TYPE_PIPE;
    BY_HANDLE_FILE_INFORMATION file;
    return GetFileType(*out)==FILE_TYPE_DISK && GetFileInformationByHandle(*out,&file) &&
        !(file.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}

static Launch *start_client(ClientHost *host,Slot *s,DWORD bytes)
{
    ClientRequest *r=s->request;
    if(!client_host_request(host,s->tool,r,bytes)) return NULL;
    WCHAR path[MAX_PATH];
    BOOL external=s->tool==ARRAYSIZE(client_names);
    if(!external && !console_path(path,host->base,client_names[s->tool].leaf)) return NULL;
    HANDLE handles[3]={0};
    Launch *client=NULL;
    if(stream(host,s,0,&handles[0]) && stream(host,s,1,&handles[1]) && stream(host,s,2,&handles[2]))
        client=ns_start_client(external?r->image:path,r,external?r->environment:host->env,handles);
    for(unsigned i=0;i<3;i++) if(handles[i]) CloseHandle(handles[i]);
    return client;
}

DWORD client_host_collect(ClientHost *host,HANDLE *waits)
{
    DWORD count=0;
    for(unsigned i=0;i<CLIENT_SLOTS;i++){
        Slot *s=&host->slots[i];
        if(s->peer) waits[count++]=s->peer;
        if(s->state==RUNNING) waits[count++]=ns_process(s->client);
        else if(s->state && s->state!=DELIVERED) waits[count++]=s->io.hEvent;
    }
    return count;
}

static BOOL exchange(ClientHost *host,Slot *s,unsigned next)
{
    HANDLE event=s->io.hEvent;
    if(!ResetEvent(event)) return FALSE;
    s->io=(OVERLAPPED){0};
    s->io.hEvent=event;
    s->state=next;
    DWORD size;
    BOOL ok;
    if(next==PROVE) ok=WriteFile(s->pipe,host->key.proof,sizeof host->key.proof,&size,&s->io);
    else if(next==RECEIVE) ok=ReadFile(s->pipe,s->request,sizeof *s->request,&size,&s->io);
    else ok=WriteFile(s->pipe,&s->code,sizeof s->code,&size,&s->io);
    s->pending=!ok && GetLastError()==ERROR_IO_PENDING;
    return ok?SetEvent(event):s->pending;
}

BOOL client_host_step(ClientHost *host,HANDLE ready)
{
    for(unsigned i=0;i<CLIENT_SLOTS;i++){
        Slot *s=&host->slots[i];
        if(!s->pipe) continue;
        if(ready==s->peer){
            /* The shell may have interrupted the Native stage. Closing its
               private job also closes the Windows client's socket. */
            clear_slot(s);
            return listen_local(host);
        }
        if(s->state==RUNNING && ready==ns_process(s->client)){
            s->code=ns_wait(s->client);
            ns_release(s->client);
            s->client=NULL;
            if(!exchange(host,s,REPLY)) clear_slot(s);
            return listen_local(host);
        }
        if(ready!=s->io.hEvent) continue;
        DWORD size;
        if((s->state==ACCEPT && !s->pending) || GetOverlappedResult(s->pipe,&s->io,&size,FALSE)){
            s->pending=FALSE;
            if(s->state==ACCEPT){
                if(admit(host,s) && exchange(host,s,PROVE)) return listen_local(host);
            }else if(s->state==PROVE && size==sizeof host->key.proof){
                s->request=calloc(1,sizeof *s->request);
                if(s->request && exchange(host,s,RECEIVE)) return TRUE;
            }else if(s->state==RECEIVE){
                s->client=start_client(host,s,size);
                free(s->request);
                s->request=NULL;
                if(s->client){s->state=RUNNING;return TRUE;}
                s->code=126;
                if(exchange(host,s,REPLY)) return TRUE;
            }else if(s->state==REPLY && size==sizeof s->code){
                s->state=DELIVERED;
                return TRUE;
            }
        }
        clear_slot(s);
        return listen_local(host);
    }
    return FALSE;
}
