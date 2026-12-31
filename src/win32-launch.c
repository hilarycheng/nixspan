/* Win32 side of the Native launch protocol. Do not copy the parent's handle
   table. Duplicate only the specified endpoints after validating the child. */
#include <windows.h>
#include <aclapi.h>
#include <bcrypt.h>
#include <sddl.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "core/nt-client.h"
#include "win32-launch.h"
#include "core/tool.h"
#include "win32-terminal.h"
#include "core/zone-history.h"
#include "core/timezone.h"
#include "core/file-mode.h"
#include "core/shebang.h"
int ns_script_kind(HANDLE file)
{
    char head[256];
    DWORD n;
    if(GetFileType(file)!=FILE_TYPE_DISK || !ReadFile(file,head,sizeof head,&n,NULL)) return 0;
    return ns_shebang(head,n);
}
unsigned ns_display_mode(HANDLE file,DWORD attrs){return ns_file_mode(file,attrs,NULL);}
#include <time.h>

int ns_localtime(long long seconds,const char *tz,struct tm *out)
{
    Zone zone;
    if(!out || seconds < -EPOCH || seconds>922337203685LL-EPOCH) return -1;
    tz_load(tz,&zone,tz_year(seconds));
    int dst=tz_daylight(&zone,seconds);
    time_t shifted=seconds+zone.offset[dst];
    if(shifted<0 || _gmtime64_s(out,&shifted)) return -1;
    out->tm_isdst=dst;
    return 0;
}
#ifdef NIXSPAN_CLIENTS
#include "core/client-host.h"
#else
enum { CLIENT_WAITS=0 };
#endif

/* Cooked console reads can block indefinitely. Only the Win32 broker may
   start a thread. The worker never accesses a Native client's shared bytes. */
typedef struct {
    HANDLE thread,ready,input;
    volatile LONG cancel;
    LONG group;
    BOOL complete,ok,watch;
    DWORD units,error;
    WCHAR line[TTY_CAP/3];
} ConsoleRead;

#ifdef NX_LIFE_PARENT
#define LIFE_POINT(n) (child->life[n]=life_now())
#else
#define LIFE_POINT(n) ((void)0)
#endif

struct Launch {
#ifdef NX_LIFE_PARENT
    long long life[12];
#ifdef NX_PROMPT_TIMING
    PromptTimes prompt;
    long long warm_ready;
#endif
#endif
    PROCESS_INFORMATION pi;
    HANDLE job,section,request,reply,streams[3];
    volatile LaunchMailbox *box;
    ULONG allowed;
    BOOL joined;
    BOOL utf8[2];
    BOOL shell,raw,leased;
    HANDLE nested_cancel;
    DWORD cooked;
    HANDLE bin,interrupt,tool_exe,tool_dll;
#ifdef NX_SHARED_HOST
    WCHAR *permit;
    HANDLE marker,repo;
#elif defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
    struct PromptResult *result;
#endif
    HANDLE release,late_image,late_dir;
    WCHAR late_path[MAX_PATH];
    volatile LONG late_state;
#ifdef NIXSPAN_CLIENTS
    ClientHost *clients;
#endif
    ConsoleRead *reader;
    struct { unsigned char text[3]; unsigned count; } tail[2];
};

/* The CRT manifest covers argv, not byte-oriented console I/O. Keep the
   setting local to this console and only while a port has a matching tty.
   The shell owns restoration even after Ctrl+C or a failed child launch. */
static SRWLOCK page_lock=SRWLOCK_INIT;
static struct { ULONG users; UINT saved; } pages[2];

static BOOL console_utf8(Launch *child,int output,BOOL enable)
{
    BOOL ok=TRUE;
    AcquireSRWLockExclusive(&page_lock);
    if(enable){
        UINT cp=output?GetConsoleOutputCP():GetConsoleCP();
        if(!cp || (pages[output].users && cp!=CP_UTF8)) ok=FALSE;
        else if(!pages[output].users){
            pages[output].saved=cp;
            if(cp!=CP_UTF8) ok=output?SetConsoleOutputCP(CP_UTF8):SetConsoleCP(CP_UTF8);
        }
        if(ok){
            pages[output].users++;
            child->utf8[output]=TRUE;
        }
    }else if(child->utf8[output]){
        child->utf8[output]=FALSE;
        if(!--pages[output].users && pages[output].saved!=CP_UTF8 &&
           (output?GetConsoleOutputCP():GetConsoleCP())==CP_UTF8){
            UINT cp=pages[output].saved;
            ok=output?SetConsoleOutputCP(cp):SetConsoleCP(cp);
        }
    }
    ReleaseSRWLockExclusive(&page_lock);
    return ok;
}

static BOOL restore_input(Launch *child)
{
    if(!child->raw) return TRUE;
    if(!SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),child->cooked)) return FALSE;
    child->raw=FALSE;
    return TRUE;
}

static void release_console(Launch *child)
{
    restore_input(child);
    for(int i=0;i<2;i++) if(child->utf8[i]) console_utf8(child,i,FALSE);
}


/* Fish requests the library-owned name. Refuse caller buffers without a capacity. */
char *ctermid(char *buf)
{
    static char name[]="/dev/tty";
    DWORD mode;
    if(buf){errno=EINVAL;return NULL;}
    if(!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&mode)){errno=ENOTTY;return NULL;}
    return name;
}

static HANDLE lock_path_sharing(const WCHAR *path,BOOL directory,ULONG extra,ULONG sharing)
{
    UNICODE_STRING name;
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&name,NULL,NULL)<0){
        SetLastError(ERROR_INVALID_NAME);
        return NULL;
    }
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.ObjectName=&name;
    IO_STATUS_BLOCK io={0};
    HANDLE file=NULL;
    ULONG mode=directory?FILE_DIRECTORY_FILE:FILE_NON_DIRECTORY_FILE;
    ULONG access=directory?FILE_TRAVERSE:FILE_READ_DATA;
    NTSTATUS result=NtOpenFile(&file,access|FILE_READ_ATTRIBUTES|SYNCHRONIZE|extra,&oa,&io,
        sharing,mode|FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&name);
    if(result<0){
        SetLastError(RtlNtStatusToDosError(result));
        return NULL;
    }
    return file;
}

static HANDLE lock_path_access(const WCHAR *path,BOOL directory,ULONG extra)
{
    return lock_path_sharing(path,directory,extra,FILE_SHARE_READ);
}

static HANDLE lock_path(const WCHAR *path,BOOL directory)
{
    return lock_path_access(path,directory,0);
}

#ifdef NX_POOL_CLIENT
static NxEndpoint nx_endpoint;
BOOL nx_session_start(const WCHAR *,NxEndpoint *);
#ifdef NX_PROMPT_POOL
static Launch *prompt_git(const WCHAR *,const WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *,BOOL *);
#endif
static Launch *nx_dispatch(const WCHAR *,const WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *);
#endif
#include "core/session.h"
#include "core/console-path.h"
#include "core/console-exec.h"

/* Serviced clients can have hard links in the Windows component store.
   Only exact system paths qualify, and the locked image must be OS-owned. */
static BOOL system_image(const WCHAR *path,const WCHAR *suffix)
{
    WCHAR file[MAX_PATH];
    UINT n=GetSystemDirectoryW(file,MAX_PATH);
    return n && n<MAX_PATH && wcslen(suffix)<MAX_PATH-n && !wcscat_s(file,MAX_PATH,suffix) &&
        CompareStringOrdinal(file,-1,path,-1,TRUE)==CSTR_EQUAL;
}

static BOOL servicing_owner(HANDLE image)
{
    PSECURITY_DESCRIPTOR sd=NULL;
    PSID owner=NULL;
    if(GetSecurityInfo(image,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,&owner,NULL,NULL,NULL,&sd)
       !=ERROR_SUCCESS) return FALSE;
    union { SID aligned; BYTE data[SECURITY_MAX_SID_SIZE]; } sid;
    WCHAR domain[256];
    DWORD bytes=sizeof sid,count=ARRAYSIZE(domain);
    SID_NAME_USE use;
    BOOL match=owner && LookupAccountNameW(NULL,L"NT SERVICE\\TrustedInstaller",sid.data,&bytes,
                                          domain,&count,&use) && EqualSid(owner,sid.data);
    LocalFree(sd);
    return match;
}

static BOOL compatible_image(HANDLE image,WORD subsystem,BOOL inbox)
{
    return (!inbox || servicing_owner(image)) && verified_pe(image,subsystem,inbox);
}

static BOOL duplicate(Launch *child,HANDLE source,HANDLE *remote)
{
    DWORD flags;
    return source && GetHandleInformation(source,&flags) && !(flags&HANDLE_FLAG_INHERIT) &&
        DuplicateHandle(GetCurrentProcess(),source,child->pi.hProcess,remote,0,FALSE,DUPLICATE_SAME_ACCESS);
}

static void discard_read(ConsoleRead *r)
{
    if(!r) return;
    if(r->thread){
        InterlockedExchange(&r->cancel,1);
        /* Cancellation can race the worker entering ReadConsoleW. Join it
           before touching its private buffer or restoring console modes. */
        for(;;){
            CancelSynchronousIo(r->thread);
            DWORD status=WaitForSingleObject(r->thread,25);
            if(status==WAIT_OBJECT_0) break;
            if(status!=WAIT_TIMEOUT) ExitProcess(125);
        }
        CloseHandle(r->thread);
        r->thread=NULL;
    }
    r->complete=FALSE;
    if(r->ready) ResetEvent(r->ready);
}

void ns_release(Launch *child)
{
    if(!child) return;
#ifdef NIXSPAN_CLIENTS
    if(child->clients) client_host_close(child->clients);
#endif
#if defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
    free(child->result);
#endif
    discard_read(child->reader);
    if(child->reader){
        if(child->reader->ready) CloseHandle(child->reader->ready);
        free(child->reader);
    }
    if(child->pi.hProcess && !child->joined) TerminateProcess(child->pi.hProcess,125);
    if(child->job) CloseHandle(child->job);
    if(child->pi.hProcess){
        WaitForSingleObject(child->pi.hProcess,3000);
        CloseHandle(child->pi.hProcess);
    }
    if(child->pi.hThread) CloseHandle(child->pi.hThread);
    if(child->box) UnmapViewOfFile((const void *)child->box);
    if(child->section) CloseHandle(child->section);
#ifdef NX_SHARED_HOST
    if(child->permit) UnmapViewOfFile(child->permit);
#endif
    if(child->bin) CloseHandle(child->bin);
    if(child->tool_exe) CloseHandle(child->tool_exe);
    if(child->tool_dll) CloseHandle(child->tool_dll);
#ifdef NX_SHARED_HOST
    if(child->marker) CloseHandle(child->marker);
    if(child->repo) CloseHandle(child->repo);
#endif
    if(child->release) CloseHandle(child->release);
    if(child->late_dir) CloseHandle(child->late_dir);
    if(child->late_image) CloseHandle(child->late_image);
    if(child->interrupt) CloseHandle(child->interrupt);
    if(child->nested_cancel) CloseHandle(child->nested_cancel);
    if(child->request) CloseHandle(child->request);
    if(child->reply) CloseHandle(child->reply);
    for(int i=0;i<3;i++) if(child->streams[i]) CloseHandle(child->streams[i]);
    release_console(child);
    free(child);
}

static BOOL prepare_tty(Launch *child,TtyPort *port)
{
    HANDLE guard=CreateMutexW(NULL,FALSE,NULL);
    HANDLE groups=CreateMutexW(NULL,FALSE,NULL);
    child->request=CreateEventW(NULL,FALSE,FALSE,NULL);
    child->reply=CreateEventW(NULL,FALSE,FALSE,NULL);
    port->magic=TTY_MAGIC;
    port->parent=GetCurrentProcessId();
    BOOL ok=duplicate(child,child->section,&port->section) &&
            duplicate(child,child->request,&port->request) &&
            duplicate(child,child->reply,&port->reply) &&
            duplicate(child,guard,&port->guard) && duplicate(child,groups,&port->groups);
    if(guard) CloseHandle(guard);
    if(groups) CloseHandle(groups);
    return ok;
}

static BOOL bind_native(Launch *child,LaunchOffer *offer,const ULONG kind[3],const HANDLE handles[3])
{
    for(int i=0;i<3;i++){
        ULONG k=kind[i];
        if(!k) continue;
        if(k>NS_STREAM_ERR || ((i==0)!=(k==NS_INPUT || k==NS_READER || k==NS_READ_FILE || k==NS_STREAM_IN))) return FALSE;
        if(k<=NS_ERROR){
            DWORD mode;
            if(!GetConsoleMode(handles[i],&mode)) return FALSE;
            child->allowed|=1u<<k;
        }else{
            DWORD type=GetFileType(handles[i]);
            if(k>=NS_STREAM_IN || (k>=NS_READ_FILE && type==FILE_TYPE_CHAR)){
                DWORD mode;
                if(k>=NS_STREAM_IN && (k!=NS_STREAM_IN+(ULONG)i || type!=FILE_TYPE_PIPE)) return FALSE;
                if(type==FILE_TYPE_CHAR && GetConsoleMode(handles[i],&mode)) return FALSE;
                /* Never give Native code an overlapped handle. Only this monitor
                   holds the duplicate and it serves exactly this stream. */
                if(!DuplicateHandle(GetCurrentProcess(),handles[i],GetCurrentProcess(),
                    &child->streams[i],0,FALSE,DUPLICATE_SAME_ACCESS)) return FALSE;
                k=NS_STREAM_IN+(ULONG)i;
            }else{
                if(type!=(DWORD)((k==NS_READER || k==NS_WRITER)?FILE_TYPE_PIPE:FILE_TYPE_DISK)) return FALSE;
                if(!duplicate(child,handles[i],&offer->stdio[i])) return FALSE;
            }
        }
        offer->kind[i]=k;
    }
    if((child->allowed || child->streams[0] || child->streams[1] || child->streams[2]) &&
       !prepare_tty(child,&offer->tty)) return FALSE;
    return TRUE;
}

/* Arguments and environment are already checked, terminated UTF-16 buffers.
   Resolve commands relative to the shell's locked installation, never cwd. */
static Launch *prepare_native(const WCHAR *name,const WCHAR *line,WCHAR *env,const ULONG kind[3],
                              const HANDLE handles[3],int *pid,BOOL shell,const WCHAR *cwd,ULONG mode)
{
    BOOL warm=mode==NS_WARM || mode==NS_LATE || mode==NS_TOOL;
#ifdef NX_LIFE_PARENT
    long long begin=life_now();
#endif
    LaunchUser identity={0};
    HANDLE dir=NULL,image=NULL;
    WCHAR path[MAX_PATH],key[80];
    ULONGLONG nonce[2];
    LaunchTicket ticket={0};
    LaunchOffer offer={0};
    DWORD len=GetModuleFileNameW(NULL,path,ARRAYSIZE(path));
    if(!len || len>=ARRAYSIZE(path) || !wcsrchr(path,L'\\') ||
       !ordinary_user(&identity,GetCurrentProcess(),TRUE) || !*name) return NULL;
    for(size_t i=0;name[i];i++){
        WCHAR ch=name[i];
        if(i>=64 || !((ch>='a' && ch<='z') || (ch>='A' && ch<='Z') ||
            (ch>='0' && ch<='9') || ch=='-' || ch=='_')) return NULL;
    }
    WCHAR *leaf=wcsrchr(path,L'\\')+1;
    size_t prefix=(size_t)(leaf-path);
    const WCHAR *interpreter=NULL;
    if(session.count){
        if(shell && (!wcscmp(name,L"bash") || !wcscmp(name,L"fish"))){
            interpreter=name;
            name=L"nxworker";
        }
        if(prefix<5 || prefix+64+5>ARRAYSIZE(path)) return NULL;
        path[prefix-1]=0;
    }else if(prefix+6+64+4+1>ARRAYSIZE(path) || wcscpy_s(leaf,ARRAYSIZE(path)-prefix,shell?L"bin":L"utils")) return NULL;
    Launch *child=calloc(1,sizeof *child);
    if(!child) return NULL;
#ifdef NX_LIFE_PARENT
    child->life[0]=begin;
#endif
#ifdef NX_LIFE_TRACE
    ticket.trace_version=NS_TRACE_VERSION;
#endif
    LIFE_POINT(1);
    dir=lock_path(path,TRUE);
    if(session.count) path[prefix-1]='\\';
    if(!dir || swprintf_s(leaf,ARRAYSIZE(path)-prefix,session.count?L"%ls.exe":shell?L"bin\\%ls.exe":L"utils\\%ls.exe",name)<0)
        goto fail;
    child->shell=shell;
    image=lock_path(path,FALSE);
    if(!image || !compatible_image(image,IMAGE_SUBSYSTEM_NATIVE,FALSE)) goto fail;
    LIFE_POINT(2);
    ticket.parent=GetCurrentProcessId();
    ticket.magic=shell?NS_SHELL:mode;
    if(BCryptGenRandom(NULL,(BYTE *)nonce,sizeof nonce,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
       swprintf_s(key,ARRAYSIZE(key),L"Local\\NixSpan%016llX%016llX",nonce[0],nonce[1])<0 ||
       !local_section_path(ticket.name,ARRAYSIZE(ticket.name),key)) goto fail;
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,FALSE};
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)",SDDL_REVISION_1,
        &sa.lpSecurityDescriptor,NULL)) goto fail;
    DWORD size=mode==NS_TOOL?sizeof(NxToolMailbox):mode==NS_LATE?sizeof(NsWarmMailbox):
               shell?sizeof(NxShellMailbox):sizeof(LaunchMailbox);
    child->section=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,size,key);
    DWORD last=GetLastError();
    LocalFree(sa.lpSecurityDescriptor);
    if(!child->section || last==ERROR_ALREADY_EXISTS) goto fail;
    child->box=MapViewOfFile(child->section,FILE_MAP_WRITE,0,0,size);
#ifdef NX_SHARED_HOST
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;0x00020004;;;OW)",SDDL_REVISION_1,
        &sa.lpSecurityDescriptor,NULL)) goto fail;
    BOOL sealed=SetKernelObjectSecurity(child->section,DACL_SECURITY_INFORMATION,sa.lpSecurityDescriptor);
    LocalFree(sa.lpSecurityDescriptor);
    if(!sealed) goto fail;
#endif
    LIFE_POINT(3);
    child->job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    /* Only the separately selected shell may fork. The job retains all
       descendants, including Native exec wrappers. */
    limits.BasicLimitInformation.ActiveProcessLimit=shell?TTY_MEMBERS:1;
#ifdef NX_SHARED_HOST
    if(worker_memory_bytes){
        limits.BasicLimitInformation.LimitFlags|=JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.ProcessMemoryLimit=worker_memory_bytes;
    }
#endif
    UNICODE_STRING data={sizeof ticket,sizeof ticket,(PWSTR)&ticket};
#ifdef NIXSPAN_CLIENTS
    ClientTicket boot={0};
    if(shell){
        boot.shell=ticket;
        if(!client_host_key(&boot.clients)) goto fail;
        data.Buffer=(PWSTR)&boot;
        data.Length=data.MaximumLength=sizeof boot;
    }
#endif
    if(!child->box || !child->job ||
       !SetInformationJobObject(child->job,JobObjectExtendedLimitInformation,&limits,sizeof limits)) goto fail;
    LIFE_POINT(4);
    if(start_native_at(&child->pi,path,env,line,&data,cwd,interpreter)<0) goto fail;
#ifdef NX_LIFE_PARENT
    child->life[5]=life_before_create;
    child->life[6]=life_after_create;
#endif
    if(!owned_image(&child->pi,path) ||
       child->pi.dwProcessId>INT_MAX || !ordinary_user(&identity,child->pi.hProcess,FALSE) ||
#ifdef NX_SHARED_HOST
       !shared_enroll(&child->pi) ||
#endif
       !AssignProcessToJobObject(child->job,child->pi.hProcess)) goto fail;
    child->joined=TRUE;
    LIFE_POINT(7);
    offer.magic=ticket.magic;
    offer.parent=ticket.parent;
    offer.child=child->pi.dwProcessId;
#ifdef NX_SHARED_HOST
    if(mode==NS_TOOL){
        HANDLE section=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,65*sizeof(WCHAR),NULL);
        if(!section) goto fail;
        child->permit=MapViewOfFile(section,FILE_MAP_WRITE,0,0,65*sizeof(WCHAR));
        HANDLE sealed_handle=NULL;
        BOOL valid=child->permit && DuplicateHandle(GetCurrentProcess(),section,child->pi.hProcess,
            &sealed_handle,SECTION_MAP_READ,FALSE,0);
        CloseHandle(section);
        if(!valid) goto fail;
        ((NxToolMailbox *)child->box)->permit=sealed_handle;
    }
#endif
    if(!bind_native(child,&offer,kind,handles)) goto fail;
#ifdef NIXSPAN_CLIENTS
    if(shell){
        child->clients=client_host_open(child->job,child->allowed,child->streams,&boot.clients);
        if(!child->clients) goto fail;
    }
#endif
    if(!warm) child->box->mounts=session;
#ifdef NX_POOL_CLIENT
    if(interpreter)
        ((NxShellMailbox *)child->box)->endpoint=nx_endpoint;
#endif
    child->box->offer=offer;
    *pid=(int)child->pi.dwProcessId;
    if(mode==NS_LATE || mode==NS_TOOL){
        if(wcscpy_s(child->late_path,MAX_PATH,path)) goto fail;
        child->late_image=image;
        child->bin=dir;
    }else{
        CloseHandle(image);
        if(shell) child->bin=dir;
        else CloseHandle(dir);
    }
    LIFE_POINT(8);
    return child;
fail:
    ns_release(child);
    if(image) CloseHandle(image);
    if(dir) CloseHandle(dir);
    return NULL;
}

#if defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
static Launch *prepare_windows(const WCHAR *,int,WCHAR *,WCHAR *,const ULONG [3],
                               const HANDLE [3],int *,const WCHAR *);
static Launch *console_port(const WCHAR *name,const WCHAR *line,WCHAR *env,const ULONG kind[3],
                            const HANDLE handles[3],int *pid)
{
    WCHAR path[MAX_PATH];
    if(!console_path(path,session.entry[0].base,name) || !line || *line!='"') return NULL;
    const WCHAR *end=wcschr(line+1,'"');
    if(!end || (end[1] && end[1]!=' ')) return NULL;
    /* Force the selected applet name even for a multicall executable. */
    size_t n=wcslen(name)+wcslen(end+1)+3;
    if(n>CLIENT_UNITS) return NULL;
    WCHAR *cmd=malloc(n*sizeof *cmd);
    if(!cmd) return NULL;
    Launch *child=NULL;
    if(swprintf_s(cmd,n,L"\"%ls\"%ls",name,end+1)>0)
        child=prepare_windows(path,0,cmd,env,kind,handles,pid,NULL);
    free(cmd);
    return child;
}
#endif

Launch *ns_prepare(const WCHAR *name,const WCHAR *line,WCHAR *env,const ULONG kind[3],
                   const HANDLE handles[3],int *pid)
{
    BOOL bash=session.count && name && !wcscmp(name,L"bash");
#ifdef NX_POOL_CLIENT
    /* GNU env can exec an interpreter. Give it a supervised shell job,
       never a single-process tool lease or a daemon credential. */
    if(session.count && name && !wcscmp(name,L"env"))
        return prepare_native(L"env",line,env,kind,handles,pid,TRUE,NULL,NS_LAUNCH);
    if(session.count && !bash){
#ifdef NX_PROMPT_POOL
        for(unsigned i=0;i<ARRAYSIZE(client_names);i++)
            if(!wcscmp(name,client_names[i].leaf))
                return console_port(client_names[i].leaf,line,env,kind,handles,pid);
        if(!wcscmp(name,L"git")){
            BOOL handled=FALSE;
            Launch *child=prompt_git(L"\\git.exe",line,env,kind,handles,pid,&handled);
            if(handled) return child;
        }
#endif
        Launch *tool=nx_dispatch(name,line,env,kind,handles,pid);
        if(tool && !wcscmp(name,L"zsh") && kind[0]==NS_INPUT){
            tool->nested_cancel=CreateEventW(NULL,FALSE,FALSE,NULL);
            if(!tool->nested_cancel){ns_release(tool);return NULL;}
        }
        return tool;
    }
#endif
    return prepare_native(name,line,env,kind,handles,pid,bash,NULL,NS_LAUNCH);
}

Launch *ns_prepare_fish(const WCHAR *line,WCHAR *env,const ULONG kind[3],const HANDLE handles[3],int *pid)
{
    return prepare_native(L"fish",line,env,kind,handles,pid,TRUE,NULL,NS_LAUNCH);
}

Launch *ns_prepare_shell(const WCHAR *line,WCHAR *env,const ULONG kind[3],const HANDLE handles[3],int *pid)
{
    return prepare_native(L"bash",line,env,kind,handles,pid,TRUE,NULL,NS_LAUNCH);
}

/* Install the wait endpoint before resuming the interpreter. The controller
   alone receives it. Its children never inherit this capability. */
BOOL ns_arm_interrupt(Launch *child)
{
    if(!child->shell || !child->box || !child->request || child->interrupt) return FALSE;
    /* The user-mode SDK omits the Native EVENT_QUERY_STATE access bit. */
    const DWORD event_query_state=0x0001;
    child->interrupt=CreateEventW(NULL,FALSE,FALSE,NULL);
    HANDLE remote;
    if(!child->interrupt || !DuplicateHandle(GetCurrentProcess(),child->interrupt,
       child->pi.hProcess,&remote,SYNCHRONIZE|event_query_state,FALSE,0)) return FALSE;
    child->box->offer.interrupt=remote;
    ConsoleRead *r=child->reader=calloc(1,sizeof *r);
    if(!r) return FALSE;
    r->ready=CreateEventW(NULL,FALSE,FALSE,NULL);
    if(!r->ready || !DuplicateHandle(GetCurrentProcess(),r->ready,
       child->pi.hProcess,&remote,SYNCHRONIZE|event_query_state,FALSE,0)) return FALSE;
    child->box->offer.read_ready=remote;
    return TRUE;
}

static void signal_group(Launch *child,LONG group)
{
    volatile TtyMessage *tty=&child->box->message;
    if(child->interrupt && group>0 && group!=(LONG)child->pi.dwProcessId){
        InterlockedExchange(&tty->nested_interrupt,group);
        InterlockedExchange(&tty->interrupt_group,group);
        SetEvent(child->interrupt);
    }
}

void ns_console_interrupt(Launch *child)
{
    signal_group(child,child->box->message.foreground);
}

/* Both console paths use the same CA bundle. Keep the caller's explicit
   certificate override and never search the working directory for a CA. */
static WCHAR *download_environment(const WCHAR *ports,const WCHAR *env)
{
    size_t size=0;
    BOOL custom=FALSE;
    while(env[size]){
        if(!_wcsnicmp(env+size,L"SSL_CERT_FILE=",14)) custom=TRUE;
        size+=wcslen(env+size)+1;
        if(size>=CLIENT_UNITS) return NULL;
    }
    size_t extra=custom?0:wcslen(ports)+ARRAYSIZE(L"SSL_CERT_FILE=\\cacert.pem");
    if(size+extra+1>CLIENT_UNITS) return NULL;
    WCHAR *block=calloc(size+extra+1,sizeof *block);
    if(!block) return NULL;
    if(!custom && swprintf_s(block,extra,L"SSL_CERT_FILE=%ls\\cacert.pem",ports)<0){
        free(block);
        return NULL;
    }
    memcpy(block+extra,env,size*sizeof *env);
    return block;
}

/* Both SDK packers quote every word. Only translate the file operand of
   the download option. URLs, headers and remote names are opaque. */
static WCHAR *download_command(const WCHAR *line,BOOL wget,const WCHAR *root)
{
    const WCHAR *pattern=wget?L" \"-O\" \"":L" \"-o\" \"";
    size_t size=wcslen(line)+1;
    const WCHAR *match=wcsstr(line,pattern);
    const WCHAR *value=match?match+wcslen(pattern):NULL;
    const WCHAR *prefix=L"";
    size_t skip=0;
    if(value && !wcsncmp(value,L"/tmp/",5)) prefix=root;
    else if(value && !wcsncmp(value,L"/dev/null\"",10)){prefix=L"NUL";skip=9;}
    size=size-skip+wcslen(prefix);
    if(size>CLIENT_UNITS) return NULL;
    WCHAR *out=malloc(size*sizeof *out);
    if(!out) return NULL;
    size_t pos=value?(size_t)(value-line):0;
    memcpy(out,line,pos*sizeof *out);
    memcpy(out+pos,prefix,wcslen(prefix)*sizeof *out);
    wcscpy_s(out+pos+wcslen(prefix),size-pos-wcslen(prefix),line+pos+skip);
    return out;
}

/* Win32 clients use their own CRT and cannot consume a Native mailbox.
   Duplicate only the three selected endpoints. Never change the inheritance
   flags on an existing descriptor or pass an unrestricted handle table. */
static BOOL windows_stream(HANDLE source,ULONG kind,int index,HANDLE *out)
{
    DWORD flags,mode;
    if(!source || !GetHandleInformation(source,&flags) || (flags&HANDLE_FLAG_INHERIT) ||
       kind==NS_CLOSED || kind>NS_STREAM_ERR ||
       ((index==0)!=(kind==NS_INPUT || kind==NS_READER || kind==NS_READ_FILE || kind==NS_STREAM_IN))) return FALSE;
    DWORD type=GetFileType(source);
    if(kind<=NS_ERROR){
        if(!GetConsoleMode(source,&mode)) return FALSE;
    }else if(kind==NS_READER || kind==NS_WRITER || kind>=NS_STREAM_IN){
        if(type!=FILE_TYPE_PIPE || (kind>=NS_STREAM_IN && kind!=NS_STREAM_IN+(ULONG)index)) return FALSE;
    }else if(type!=FILE_TYPE_DISK && (type!=FILE_TYPE_CHAR || GetConsoleMode(source,&mode))) return FALSE;
    return DuplicateHandle(GetCurrentProcess(),source,GetCurrentProcess(),out,0,TRUE,DUPLICATE_SAME_ACCESS);
}

static Launch *prepare_windows(const WCHAR *path,int helpers,WCHAR *line,WCHAR *env,const ULONG kind[3],
                              const HANDLE handles[3],int *pid,const WCHAR *cwd)
{
    /* Hold both directory and image through verification. */
    BOOL external=helpers==2;
    if(external && !console_name(path)) return NULL;
    WCHAR parent[MAX_PATH];
    LaunchUser identity={0};
    if(!path || !path[0] || path[1]!=':' || path[2]!='\\' ||
       wcsnlen(path,MAX_PATH)>=MAX_PATH || wcscpy_s(parent,MAX_PATH,path) ||
       !ordinary_user(&identity,GetCurrentProcess(),TRUE)) return NULL;
    WCHAR *leaf=wcsrchr(parent,L'\\');
    if(!leaf || leaf<=parent+2 || !leaf[1]) return NULL;
    BOOL curl=CompareStringOrdinal(leaf,-1,L"\\curl.exe",-1,TRUE)==CSTR_EQUAL;
    BOOL wget=!_wcsicmp(leaf,L"\\wget.exe");
    WCHAR installed[MAX_PATH];
    BOOL download=(wget || curl) && session.count &&
        console_path(installed,session.entry[0].base,wget?L"wget":L"curl") && !_wcsicmp(installed,path);
    BOOL nvim=!helpers && session.count && !_wcsicmp(leaf,L"\\nvim.exe") &&
        console_path(installed,session.entry[0].base,L"nvim") && !_wcsicmp(installed,path);
    BOOL vim=!helpers && session.count && !_wcsicmp(leaf,L"\\vim.exe") &&
        console_path(installed,session.entry[0].base,L"vim") && !_wcsicmp(installed,path);
    const WCHAR *roff=helpers?NULL:roff_tool(path,leaf);
    BOOL formatter=roff && !wcscmp(roff,L"groff");
    BOOL inbox=!external && ((curl && !download) || !_wcsicmp(leaf,L"\\tar.exe") || !_wcsicmp(leaf,L"\\ping.exe"));
    BOOL unpack=session.count && !_wcsicmp(leaf,L"\\unzip.exe");
    BOOL java=!_wcsicmp(leaf,L"\\java.exe");
    /* Never fall back to the single-link policy on a failed system lookup. */
    if(!external && wget && !download) return NULL;
    if(inbox && !system_image(path,leaf)) return NULL;
    *leaf=0;
    HANDLE directory=lock_path(parent,TRUE);
    if(!directory) return NULL;
    HANDLE image=lock_path_access(path,FALSE,inbox?READ_CONTROL:0);
    Launch *child=NULL;
    SIZE_T bytes=0;
    HANDLE streams[3]={0};
    STARTUPINFOEXW si={0};
    BOOL ready=FALSE,ok=FALSE;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    WCHAR *download_env=NULL,*download_line=NULL;
    if(!image || !compatible_image(image,IMAGE_SUBSYSTEM_WINDOWS_CUI,inbox)) goto done;
    if(external || unpack || nvim || vim || roff){
        if(!vim){
            download_env=nvim?editor_environment(parent):roff?roff_environment(parent):console_environment(env);
            if(!download_env) goto done;
            env=download_env;
        }
        download_line=console_arguments(line,java,nvim || vim);
        if(!download_line) goto done;
        line=download_line;
    }else if(download){
        download_env=download_environment(parent,env);
        download_line=download_command(line,wget,session.entry[0].base);
        if(!download_env || !download_line) goto done;
        env=download_env;
        line=download_line;
    }
    child=calloc(1,sizeof *child);
    if(!child) goto done;
    child->job=CreateJobObjectW(NULL,NULL);
    /* The editor, formatter and selected clients start helpers. Bound their tree on
       cancellation or when the shell releases the stage. */
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit=(helpers && !curl) || nvim || formatter?16:1;
    if(nvim || formatter){
        limits.BasicLimitInformation.LimitFlags|=JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.JobMemoryLimit=256U*1024*1024;
    }
    if(!child->job || !SetInformationJobObject(child->job,JobObjectExtendedLimitInformation,
                                                &limits,sizeof limits)) goto done;
    InitializeProcThreadAttributeList(NULL,2,0,&bytes);
    if(!bytes || bytes>65536) goto done;
    si.lpAttributeList=malloc(bytes);
    if(!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList,2,0,&bytes)) goto done;
    ready=TRUE;
    for(int i=0;i<3;i++) if(!windows_stream(handles[i],kind[i],i,&streams[i])) goto done;
    si.StartupInfo.cb=sizeof si;
    si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput=streams[0];
    si.StartupInfo.hStdOutput=streams[1];
    si.StartupInfo.hStdError=streams[2];
    if(!UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  streams,sizeof streams,NULL,NULL) ||
       !UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                  &child->job,sizeof child->job,NULL,NULL) ||
       !CreateProcessW(path,line,NULL,NULL,TRUE,CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT|
                       EXTENDED_STARTUPINFO_PRESENT|CREATE_NEW_PROCESS_GROUP,
                       env,cwd,&si.StartupInfo,&child->pi) ||
       !owned_image(&child->pi,path) || child->pi.dwProcessId>INT_MAX ||
       !ordinary_user(&identity,child->pi.hProcess,FALSE) ||
       !IsProcessInJob(child->pi.hProcess,child->job,&child->joined) || !child->joined) goto done;
    if(!helpers){
        if(kind[0]==NS_INPUT && !console_utf8(child,0,TRUE)) goto done;
        if((kind[1]<=NS_ERROR || kind[2]<=NS_ERROR) && !console_utf8(child,1,TRUE)) goto done;
    }
    *pid=(int)child->pi.dwProcessId;
    ok=TRUE;
done:
    free(download_env);
    free(download_line);
    if(ready) DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    for(int i=0;i<3;i++) if(streams[i]) CloseHandle(streams[i]);
    if(image) CloseHandle(image);
    CloseHandle(directory);
    if(!ok){ns_release(child);return NULL;}
    return child;
}

#include "core/prewarm.h"
#ifdef NX_POOL_CLIENT
#include "core/tool-client.h"
#endif
#if defined(NX_SHARED_HOST) || (defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT))
#include "core/prompt-pool.h"
#endif

Launch *ns_prepare_windows(const WCHAR *path,int helpers,WCHAR *line,WCHAR *env,const ULONG kind[3],
                           const HANDLE handles[3],int *pid)
{
#if defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
    if(helpers==1 && session.count){
        BOOL handled=FALSE;
        Launch *child=prompt_git(path,line,env,kind,handles,pid,&handled);
        if(handled) return child;
    }
#endif
    return prepare_windows(path,helpers,line,env,kind,handles,pid,NULL);
}

#ifdef NIXSPAN_CLIENTS
BOOL ns_native_adapter(const WCHAR *path)
{
    HANDLE image=lock_path(path,FALSE);
    if(!image) return FALSE;
    BOOL ok=compatible_image(image,IMAGE_SUBSYSTEM_NATIVE,FALSE);
    CloseHandle(image);
    return ok;
}

Launch *ns_start_client(const WCHAR *path,ClientRequest *request,WCHAR *env,const HANDLE handles[3])
{
    HANDLE directory=lock_path(request->cwd,TRUE);
    if(!directory) return NULL;
    int pid=0;
    Launch *child=prepare_windows(path,path==request->image?2:0,request->line,env,request->kind,handles,&pid,request->cwd);
    CloseHandle(directory);
    if(child && !ns_resume(child,pid)){ns_release(child);return NULL;}
    return child;
}
#endif

int ns_resume(Launch *child,int group)
{
#if defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
    if(child->result) return group==(int)GetCurrentProcessId() || group==child->result->pid;
#endif
    if(child->late_image){
        BOOL valid=group==(int)child->pi.dwProcessId;
#ifdef NX_POOL_CLIENT
        if(child->leased && group>0) valid=TRUE;
#endif
        if(!valid || InterlockedCompareExchange(&child->late_state,3,2)!=2) return FALSE;
    }
    if(!child->box || child->shell) return ResumeThread(child->pi.hThread)==1;
    volatile TtyMessage *tty=&child->box->message;
    tty->leader=(int)GetCurrentProcessId();
    tty->foreground=group;
    tty->members[0].pid=tty->leader;
    tty->members[0].group=group;
    LIFE_POINT(9);
    BOOL ok;
    if(child->release) ok=SetEvent(child->release);
    else ok=ResumeThread(child->pi.hThread)==1;
#ifdef NX_PROMPT_TIMING
    child->prompt.resumed=life_now();
#endif
    return ok;
}

HANDLE ns_process(const Launch *child){return child->pi.hProcess;}
int ns_terminate(const Launch *child,DWORD status){
#if defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
    if(child->result) return 1;
#endif
    /* A foreground interpreter can have its own foreground pipeline.
       Forward SIGINT only. Explicit termination still closes its full job. */
    if(child->nested_cancel && child->box && status==0x40000002u){
        volatile TtyMessage *tty=&child->box->message;
        LONG group=tty->foreground;
        if(group>0 && group!=(LONG)child->pi.dwProcessId && group!=tty->leader){
            InterlockedExchange(&tty->nested_interrupt,group);
            if(SetEvent(child->nested_cancel)) return 1;
        }
    }
    return TerminateJobObject(child->job,status);
}

static BOOL stream_eof(DWORD error)
{
    return error==ERROR_BROKEN_PIPE || error==ERROR_PIPE_NOT_CONNECTED || error==ERROR_HANDLE_EOF;
}

/* The pipe may be overlapped even for synchronous Rust stdio. An outstanding
   operation owns its OVERLAPPED and buffer until completion, including after
   cancellation. Never let a child choose the host handle or operation size. */
static LONG pipe_io(HANDLE process,HANDLE h,void *data,DWORD count,BOOL write)
{
    OVERLAPPED ov={0};
    DWORD n=0;
    if(!count) return 0;
    if(count>65536){SetLastError(ERROR_INVALID_PARAMETER);return -1;}
    ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!ov.hEvent) return -1;
    BOOL ok=write?WriteFile(h,data,count,&n,&ov):ReadFile(h,data,count,&n,&ov);
    if(!ok && GetLastError()==ERROR_IO_PENDING){
        HANDLE waits[]={ov.hEvent,process};
        if(WaitForMultipleObjects(process?2:1,waits,FALSE,INFINITE)!=WAIT_OBJECT_0)
            CancelIoEx(h,&ov);
        ok=GetOverlappedResult(h,&ov,&n,TRUE);
    }
    DWORD error=GetLastError();
    CloseHandle(ov.hEvent);
    if(!ok && !write && stream_eof(error)) return 0;
    if(!ok || n>count || (write && !n)){
        SetLastError(ok?ERROR_WRITE_FAULT:error);
        return -1;
    }
    return (LONG)n;
}

int ns_pipe_read(HANDLE h,void *buf,DWORD len){return pipe_io(NULL,h,buf,len,FALSE);}
int ns_pipe_write(HANDLE h,const void *buf,DWORD len){return pipe_io(NULL,h,(void *)buf,len,TRUE);}

static LONG serve_stream(Launch *child,ULONG op,ULONG count,char *buf)
{
    volatile TtyMessage *tty=&child->box->message;
    ULONG index=op==TTY_STREAM_POLL?0:op-TTY_STREAM_READ;
    if(index>=3 || !count || count>TTY_CAP) return -1;
    HANDLE h=child->streams[index];
    if(!h) return -1;
    DWORD n=0,type=GetFileType(h);
    if(op==TTY_STREAM_POLL){
        if(count!=1) return -1;
        if(type==FILE_TYPE_CHAR) return 1;
        if(PeekNamedPipe(h,NULL,0,NULL,&n,NULL)) return n>0;
        return stream_eof(GetLastError())?1:-1;
    }
    if(index) for(ULONG i=0;i<count;i++) buf[i]=tty->bytes[i];
    if(type==FILE_TYPE_PIPE){
        LONG bytes=pipe_io(child->pi.hProcess,h,buf,count,index!=0);
        if(bytes<0) return -1;
        n=(DWORD)bytes;
    }else if(type==FILE_TYPE_CHAR){
        BOOL ok=index?WriteFile(h,buf,count,&n,NULL):ReadFile(h,buf,count,&n,NULL);
        if(!ok) return !index && stream_eof(GetLastError())?0:-1;
    }else return -1;
    if(n>count) return -1;
    if(!index) for(DWORD i=0;i<n;i++) tty->bytes[i]=buf[i];
    return (LONG)n;
}

/* Readline writes a byte at a time. Hold at most one incomplete UTF-8
   scalar per shell stream. Files and byte pipes never enter this path. */
static LONG write_terminal(Launch *child,ULONG op,ULONG count)
{
    const int index=op==TTY_OUT?0:1;
    HANDLE h=GetStdHandle(index?STD_ERROR_HANDLE:STD_OUTPUT_HANDLE);
    if(!(child->allowed&(1u<<(index?NS_ERROR:NS_OUTPUT)))) return -1;
    unsigned char bytes[TTY_CAP+3];
    WCHAR wide[TTY_CAP+3];
    unsigned start=child->tail[index].count;
    if(start>3 || count>TTY_CAP) return -1;
    for(unsigned i=0;i<start;i++) bytes[i]=child->tail[index].text[i];
    for(ULONG i=0;i<count;i++) bytes[start+i]=(unsigned char)child->box->message.bytes[i];
    unsigned n=start+count;
    unsigned pending=0;
    if(child->shell && n && count){
        unsigned i=n-1;
        while(i && n-i<4 && (bytes[i]&0xc0)==0x80) --i;
        unsigned c=bytes[i];
        unsigned width=c<0xc2 || c>0xf4?1:c<0xe0?2:c<0xf0?3:4;
        if(width>n-i) pending=n-i;
    }
    unsigned complete=n-pending;
    if(complete){
        int chars=MultiByteToWideChar(CP_UTF8,0,(const char *)bytes,(int)complete,wide,TTY_CAP+3);
        DWORD written;
        if(!chars || !WriteConsoleW(h,wide,(DWORD)chars,&written,NULL) || written!=(DWORD)chars) return -1;
    }
    for(unsigned i=0;i<pending;i++) child->tail[index].text[i]=bytes[complete+i];
    child->tail[index].count=pending;
    return (LONG)count;
}

static LONG shell_input(Launch *child,HANDLE h,DWORD mode,ULONG op,ULONG count)
{
    volatile TtyMessage *tty=&child->box->message;
    DWORD bits=ENABLE_LINE_INPUT|ENABLE_ECHO_INPUT|ENABLE_PROCESSED_INPUT;
    if(child->raw){
        if((mode&bits) || !(mode&ENABLE_VIRTUAL_TERMINAL_INPUT)) return -1;
    }else if(!(mode&ENABLE_LINE_INPUT)) return -1;
    if(!count && (op==TTY_RAW || op==TTY_LINE || op==TTY_NOECHO || op==TTY_GET)){
        if(op==TTY_RAW && !child->raw){
            discard_read(child->reader);
            if(!SetConsoleMode(h,(mode&~bits)|ENABLE_VIRTUAL_TERMINAL_INPUT)) return -1;
            child->cooked=mode;
            child->raw=TRUE;
        }else if(child->raw && (op==TTY_LINE || op==TTY_NOECHO)){
            /* An explicit line mode selects echo independently of the
               saved mode. Automatic cleanup still restores it exactly. */
            DWORD next=child->cooked&~ENABLE_ECHO_INPUT;
            if(op==TTY_LINE) next|=ENABLE_ECHO_INPUT;
            if(!SetConsoleMode(h,next)) return -1;
            child->raw=FALSE;
            if(child->reader){
                child->reader->watch=FALSE;
                if(!ResetEvent(child->reader->ready)) return -1;
            }
        }
        tty->raw=child->raw?1u:op==TTY_NOECHO?2u:0u;
        return 0;
    }
    if(child->raw && op==TTY_POLL && (count==1 || count==4)){
        LONG available=console_raw_poll(h,count);
        if(child->reader && count==1) child->reader->watch=!available;
        return available;
    }
    if(child->raw && op==TTY_READ && count==TTY_CAP) return console_raw_input(h,tty);
    return -1;
}

static DWORD WINAPI read_console_line(void *arg)
{
    ConsoleRead *r=arg;
    if(InterlockedCompareExchange(&r->cancel,0,0)) return 0;
    SetLastError(ERROR_SUCCESS);
    r->ok=ReadConsoleW(r->input,r->line,ARRAYSIZE(r->line),&r->units,NULL);
    r->error=GetLastError();
    return 0;
}

static LONG start_read(Launch *child,HANDLE input)
{
    ConsoleRead *r=child->reader;
    LONG group=child->box->message.foreground;
    if(group<=0) return -1;
    if(r->thread || r->complete){
        if(group==r->group) return TTY_BUSY;
        discard_read(r);
    }
    r->group=group;
    r->input=input;
    r->units=0;
    r->ok=FALSE;
    InterlockedExchange(&r->cancel,0);
    r->thread=CreateThread(NULL,128*1024,read_console_line,r,STACK_SIZE_PARAM_IS_A_RESERVATION,NULL);
    return r->thread?TTY_PENDING:-1;
}

static BOOL finish_read(Launch *child)
{
    ConsoleRead *r=child->reader;
    CloseHandle(r->thread);
    r->thread=NULL;
    volatile TtyMessage *tty=&child->box->message;
    if(r->group!=tty->foreground) return TRUE;
    /* With processed input, Ctrl+C can complete a read with zero units
       before the console callback runs. Do not race the signal with EOF. */
    if((!r->ok || !r->units) &&
       (r->error==ERROR_OPERATION_ABORTED || tty->interrupt_group==r->group)){
        if(r->group!=(LONG)child->pi.dwProcessId){
            /* A delayed cancellation belongs only to the original reader. */
            signal_group(child,r->group);
            return TRUE;
        }
        r->error=ERROR_OPERATION_ABORTED;
        r->ok=FALSE;
    }
    r->complete=TRUE;
    return SetEvent(r->ready);
}

static LONG copy_line(volatile TtyMessage *tty,WCHAR *wide,DWORD n)
{
    if(n>TTY_CAP/3) return -1;
    if(!n || wide[0]==4 || wide[0]==26) return 0;
    if(n>=2 && wide[n-2]=='\r' && wide[n-1]=='\n') wide[--n-1]='\n';
    char text[TTY_CAP];
    int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,(int)n,text,TTY_CAP,NULL,NULL);
    if(!bytes) return -1;
    for(int i=0;i<bytes;i++) tty->bytes[i]=text[i];
    return bytes;
}

/* An interrupt can terminate a foreground tool before the console host
   completes its line read. The monitor must be able to reap either first.
   Keep the buffer private until the reader has exited on every path. */
static LONG read_tool_line(Launch *child,HANDLE input)
{
    ConsoleRead r={.input=input};
    volatile TtyMessage *tty=&child->box->message;
    LONG group=tty->foreground;
    if(child->nested_cancel && group>0 && tty->nested_interrupt==group)
        return TTY_INTERRUPTED;
    r.thread=CreateThread(NULL,128*1024,read_console_line,&r,STACK_SIZE_PARAM_IS_A_RESERVATION,NULL);
    if(!r.thread) return -1;
    HANDLE waits[]={child->pi.hProcess,r.thread,child->nested_cancel};
    DWORD status;
    /* Ctrl+C can arrive between two reads, before ReadConsoleW starts.
       Ignore a stale notification for a previously completed pipeline. */
    do{
        status=WaitForMultipleObjects(child->nested_cancel?3:2,waits,FALSE,INFINITE);
    }while(status==WAIT_OBJECT_0+2 && tty->nested_interrupt!=group);
    if(status!=WAIT_OBJECT_0+1){
        discard_read(&r);
        return status==WAIT_OBJECT_0+2?TTY_INTERRUPTED:-1;
    }
    CloseHandle(r.thread);
    if(child->nested_cancel && group>0 && tty->nested_interrupt==group)
        return TTY_INTERRUPTED;
    if((!r.ok || !r.units) && r.error==ERROR_OPERATION_ABORTED){
        /* The console can cancel this read before the Ctrl handler runs.
           Let it signal the job before a retry can consume shell input.
           Keep the wait bounded for unrelated I/O cancellation. */
        WaitForSingleObject(child->pi.hProcess,100);
        return TTY_INTERRUPTED;
    }
    return r.ok?copy_line(&child->box->message,r.line,r.units):-1;
}

static LONG serve(Launch *child)
{
    volatile TtyMessage *tty=&child->box->message;
    ULONG op=tty->op,count=tty->count;
    char text[TTY_CAP];
    if(count>TTY_CAP) return -1;
    if(op>=TTY_STREAM_READ && op<=TTY_STREAM_POLL) return serve_stream(child,op,count,text);
    if((op==TTY_OUT || op==TTY_ERR) && count) return write_terminal(child,op,count);
    if(op==TTY_SIZE && count==0){
        CONSOLE_SCREEN_BUFFER_INFO info;
        if(!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE),&info)) return -1;
        tty->rows=(ULONG)(info.srWindow.Bottom-info.srWindow.Top+1);
        tty->cols=(ULONG)(info.srWindow.Right-info.srWindow.Left+1);
        return 0;
    }
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    if(!(child->allowed&(1u<<NS_INPUT)) || !GetConsoleMode(input,&mode)) return -1;
    if(op==TTY_COLLECT){
        ConsoleRead *r=child->reader;
        if(!r || !r->complete || count!=TTY_CAP || r->group!=tty->foreground) return -1;
        r->complete=FALSE;
        if(!r->ok) return r->error==ERROR_OPERATION_ABORTED?TTY_INTERRUPTED:-1;
        return copy_line(tty,r->line,r->units);
    }
    if(op==TTY_GET && !count){
        tty->raw=!(mode&ENABLE_LINE_INPUT)?1u:(mode&ENABLE_ECHO_INPUT)?0u:2u;
        return 0;
    }
    if(!count && (op==TTY_FLUSH || op==TTY_TEMP_RAW)){
        if(!ns_foreground((int)child->pi.dwProcessId)) return -1;
        if(op==TTY_TEMP_RAW) return shell_input(child,input,mode,TTY_RAW,0);
        discard_read(child->reader);
        return FlushConsoleInputBuffer(input)?0:-1;
    }
    if(!count && (op==TTY_NOECHO || op==TTY_LINE || op==TTY_RAW)){
        if(!ns_foreground((int)child->pi.dwProcessId)) return -1;
        if((child->shell && op==TTY_RAW) || child->raw){
            return shell_input(child,input,mode,op,count);
        }
        DWORD bits=ENABLE_LINE_INPUT|ENABLE_ECHO_INPUT|ENABLE_PROCESSED_INPUT;
        DWORD next=mode&~bits;
        if(op==TTY_RAW) next|=ENABLE_VIRTUAL_TERMINAL_INPUT;
        else{
            if(!(mode&ENABLE_LINE_INPUT)) next&=~ENABLE_VIRTUAL_TERMINAL_INPUT;
            next|=ENABLE_LINE_INPUT|ENABLE_PROCESSED_INPUT;
            if(op==TTY_LINE) next|=ENABLE_ECHO_INPUT;
        }
        if(next==mode) return 0;
        discard_read(child->reader);
        return SetConsoleMode(input,next)?0:-1;
    }
    if(child->raw || (child->shell && op!=TTY_READ)) return shell_input(child,input,mode,op,count);
    if(op!=TTY_READ || count!=TTY_CAP || !(mode&ENABLE_LINE_INPUT)) return -1;
    /* The shell gives the terminal to the group just after spawn. */
    for(int i=0;!ns_foreground((int)child->pi.dwProcessId);i++){
        if(i==20 || WaitForSingleObject(child->pi.hProcess,5)!=WAIT_TIMEOUT) return -1;
    }
    if(child->reader) return start_read(child,input);
    return read_tool_line(child,input);
}

#ifdef NX_LIFE_PARENT
#include "lifecycle/record.h"
#endif
DWORD ns_wait(Launch *child)
{
#if defined(NX_PROMPT_POOL) && defined(NX_POOL_CLIENT)
    if(child->result){
        struct PromptResult *r=child->result;
        if(r->size){
            int sent=ns_pipe_write(child->streams[1],r->text,r->size);
            CloseHandle(child->streams[1]);
            child->streams[1]=NULL;
            if(sent!=(int)r->size) return 125;
        }
        return r->code;
    }
#endif
    for(;;){
        HANDLE reading=child->reader?child->reader->thread:NULL;
        HANDLE waits[4+CLIENT_WAITS]={child->pi.hProcess,reading?reading:child->request,child->request};
        DWORD base=reading?3:child->request?2:1;
        BOOL watch=child->reader && child->reader->watch && child->raw && !reading;
        if(watch) waits[base++]=GetStdHandle(STD_INPUT_HANDLE);
        DWORD total=base;
#ifdef NIXSPAN_CLIENTS
        if(child->clients) total+=client_host_collect(child->clients,waits+base);
#endif
        DWORD status=WaitForMultipleObjects(total,waits,FALSE,INFINITE);
        if(status==WAIT_OBJECT_0){
            LIFE_POINT(10);
            DWORD code;
            /* Restore before reporting the status, even for a background job
               whose process handle stays in the registry until waitpid. */
            discard_read(child->reader);
            if(!restore_input(child)) return 125;
            for(int i=0;i<2;i++)
                if(child->tail[i].count && write_terminal(child,i?TTY_ERR:TTY_OUT,0)<0) return 125;
            release_console(child);
            if(!GetExitCodeProcess(child->pi.hProcess,&code)) return 125;
#ifdef NX_LIFE_PARENT
            LIFE_POINT(11);
            if(child->box && !child->shell && child->joined) life_record(child,code);
#endif
            return code;
        }
        if(watch && status==WAIT_OBJECT_0+base-1){
            /* Arm only after an empty poll. Never remove a key on behalf of
               the Native foreground process. Ignore non-key console records. */
            child->reader->watch=FALSE;
            if(console_raw_available(waits[base-1])>0 && !SetEvent(child->reader->ready)) return 125;
            continue;
        }
        if(reading && status==WAIT_OBJECT_0+1){
            if(!finish_read(child)) return 125;
            continue;
        }
#ifdef NIXSPAN_CLIENTS
        if(status>=WAIT_OBJECT_0+base && status<WAIT_OBJECT_0+total){
            if(!client_host_step(child->clients,waits[status-WAIT_OBJECT_0])) return 125;
            continue;
        }
#endif
        if(status!=WAIT_OBJECT_0+(reading?2:1)) return 125;
        child->box->message.result=serve(child);
        if(!SetEvent(child->reply)) return 125;
    }
}
