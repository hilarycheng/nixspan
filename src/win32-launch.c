/* Win32 side of the Native launch protocol. Do not copy the parent's handle
   table. Duplicate only the specified endpoints after validating the child. */
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "nt-client.h"
#include "launch.h"

typedef struct {
    PROCESS_INFORMATION pi;
    HANDLE job,section,request,reply,streams[3];
    volatile LaunchMailbox *box;
    ULONG allowed;
    BOOL joined;
} Launch;

int ns_foreground(int pid);

/* Fish requests the library-owned name. Refuse caller buffers without a capacity. */
char *ctermid(char *buf)
{
    static char name[]="/dev/tty";
    DWORD mode;
    if(buf){errno=EINVAL;return NULL;}
    if(!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&mode)){errno=ENOTTY;return NULL;}
    return name;
}

static HANDLE lock_path(const WCHAR *path,BOOL directory)
{
    UNICODE_STRING name;
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&name,NULL,NULL)<0) return NULL;
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    oa.ObjectName=&name;
    IO_STATUS_BLOCK io={0};
    HANDLE file=NULL;
    ULONG mode=directory?FILE_DIRECTORY_FILE:FILE_NON_DIRECTORY_FILE;
    ULONG access=directory?FILE_TRAVERSE:FILE_READ_DATA;
    NTSTATUS result=NtOpenFile(&file,access|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
        FILE_SHARE_READ,mode|FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&name);
    return result<0?NULL:file;
}

static BOOL native_image(HANDLE image)
{
    BY_HANDLE_FILE_INFORMATION info;
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 nt;
    DWORD got;
    if(!GetFileInformationByHandle(image,&info) || info.nNumberOfLinks!=1 ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       !ReadFile(image,&dos,sizeof dos,&got,NULL) || got!=sizeof dos ||
       dos.e_magic!=IMAGE_DOS_SIGNATURE || dos.e_lfanew<(LONG)sizeof dos ||
       dos.e_lfanew>1024*1024 || SetFilePointer(image,dos.e_lfanew,NULL,FILE_BEGIN)==INVALID_SET_FILE_POINTER ||
       !ReadFile(image,&nt,sizeof nt,&got,NULL) || got!=sizeof nt) return FALSE;
    return nt.Signature==IMAGE_NT_SIGNATURE && nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 &&
        (nt.FileHeader.Characteristics&IMAGE_FILE_EXECUTABLE_IMAGE) &&
        !(nt.FileHeader.Characteristics&IMAGE_FILE_DLL) &&
        nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
        nt.OptionalHeader.Subsystem==IMAGE_SUBSYSTEM_NATIVE;
}

static BOOL duplicate(Launch *child,HANDLE source,HANDLE *remote)
{
    DWORD flags;
    return source && GetHandleInformation(source,&flags) && !(flags&HANDLE_FLAG_INHERIT) &&
        DuplicateHandle(GetCurrentProcess(),source,child->pi.hProcess,remote,0,FALSE,DUPLICATE_SAME_ACCESS);
}

void ns_release(Launch *child)
{
    if(!child) return;
    if(child->pi.hProcess && !child->joined) TerminateProcess(child->pi.hProcess,125);
    if(child->job) CloseHandle(child->job);
    if(child->pi.hProcess){
        WaitForSingleObject(child->pi.hProcess,3000);
        CloseHandle(child->pi.hProcess);
    }
    if(child->pi.hThread) CloseHandle(child->pi.hThread);
    if(child->box) UnmapViewOfFile((const void *)child->box);
    if(child->section) CloseHandle(child->section);
    if(child->request) CloseHandle(child->request);
    if(child->reply) CloseHandle(child->reply);
    for(int i=0;i<3;i++) if(child->streams[i]) CloseHandle(child->streams[i]);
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

/* Arguments and environment are already checked, terminated UTF-16 buffers.
   Resolve commands relative to the shell's locked installation, never cwd. */
Launch *ns_prepare(const WCHAR *name,const WCHAR *line,WCHAR *env,const ULONG kind[3],
                   const HANDLE handles[3],int *pid)
{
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
    if(prefix+6+64+4+1>ARRAYSIZE(path) || wcscpy_s(leaf,ARRAYSIZE(path)-prefix,L"sbase")) return NULL;
    Launch *child=calloc(1,sizeof *child);
    if(!child) return NULL;
    dir=lock_path(path,TRUE);
    if(!dir || swprintf_s(leaf,ARRAYSIZE(path)-prefix,L"sbase\\%ls.exe",name)<0) goto fail;
    image=lock_path(path,FALSE);
    if(!image || !native_image(image)) goto fail;
    ticket.parent=GetCurrentProcessId();
    ticket.magic=NS_LAUNCH;
    if(BCryptGenRandom(NULL,(BYTE *)nonce,sizeof nonce,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
       swprintf_s(key,ARRAYSIZE(key),L"Local\\NixSpan%016llX%016llX",nonce[0],nonce[1])<0 ||
       !local_section_path(ticket.name,ARRAYSIZE(ticket.name),key)) goto fail;
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,FALSE};
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)",SDDL_REVISION_1,
        &sa.lpSecurityDescriptor,NULL)) goto fail;
    child->section=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(LaunchMailbox),key);
    DWORD last=GetLastError();
    LocalFree(sa.lpSecurityDescriptor);
    if(!child->section || last==ERROR_ALREADY_EXISTS) goto fail;
    child->box=MapViewOfFile(child->section,FILE_MAP_WRITE,0,0,sizeof(LaunchMailbox));
    child->job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    UNICODE_STRING data={sizeof ticket,sizeof ticket,(PWSTR)&ticket};
    if(!child->box || !child->job ||
       !SetInformationJobObject(child->job,JobObjectExtendedLimitInformation,&limits,sizeof limits) ||
       start_native(&child->pi,path,env,line,&data)<0 || !owned_image(&child->pi,path) ||
       child->pi.dwProcessId>INT_MAX || !ordinary_user(&identity,child->pi.hProcess,FALSE) ||
       !AssignProcessToJobObject(child->job,child->pi.hProcess)) goto fail;
    child->joined=TRUE;
    offer.magic=NS_LAUNCH;
    offer.parent=ticket.parent;
    offer.child=child->pi.dwProcessId;
    for(int i=0;i<3;i++){
        ULONG k=kind[i];
        if(!k) continue;
        if(k>NS_STREAM_ERR || ((i==0)!=(k==NS_INPUT || k==NS_READER || k==NS_READ_FILE || k==NS_STREAM_IN))) goto fail;
        if(k<=NS_ERROR){
            DWORD mode;
            if(!GetConsoleMode(handles[i],&mode)) goto fail;
            child->allowed|=1u<<k;
        }else{
            DWORD type=GetFileType(handles[i]);
            if(k>=NS_STREAM_IN || (k>=NS_READ_FILE && type==FILE_TYPE_CHAR)){
                DWORD mode;
                if(k>=NS_STREAM_IN && (k!=NS_STREAM_IN+(ULONG)i || type!=FILE_TYPE_PIPE)) goto fail;
                if(type==FILE_TYPE_CHAR && GetConsoleMode(handles[i],&mode)) goto fail;
                /* Never give Native code an overlapped handle. Only this monitor
                   holds the duplicate and it serves exactly this stream. */
                if(!DuplicateHandle(GetCurrentProcess(),handles[i],GetCurrentProcess(),
                    &child->streams[i],0,FALSE,DUPLICATE_SAME_ACCESS)) goto fail;
                k=NS_STREAM_IN+(ULONG)i;
            }else{
                if(type!=((k==NS_READER || k==NS_WRITER)?FILE_TYPE_PIPE:FILE_TYPE_DISK)) goto fail;
                if(!duplicate(child,handles[i],&offer.stdio[i])) goto fail;
            }
        }
        offer.kind[i]=k;
    }
    if((child->allowed || child->streams[0] || child->streams[1] || child->streams[2]) &&
       !prepare_tty(child,&offer.tty)) goto fail;
    child->box->offer=offer;
    *pid=(int)child->pi.dwProcessId;
    CloseHandle(image);
    CloseHandle(dir);
    return child;
fail:
    ns_release(child);
    if(image) CloseHandle(image);
    if(dir) CloseHandle(dir);
    return NULL;
}

int ns_resume(Launch *child,int group)
{
    volatile TtyMessage *tty=&child->box->message;
    tty->leader=(int)GetCurrentProcessId();
    tty->foreground=group;
    tty->members[0].pid=tty->leader;
    tty->members[0].group=group;
    return ResumeThread(child->pi.hThread)==1;
}

HANDLE ns_process(const Launch *child){return child->pi.hProcess;}
int ns_terminate(const Launch *child,DWORD status){return TerminateJobObject(child->job,status);}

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

static LONG serve(Launch *child)
{
    volatile TtyMessage *tty=&child->box->message;
    ULONG op=tty->op,count=tty->count;
    WCHAR wide[TTY_CAP];
    char text[TTY_CAP];
    DWORD n;
    if(count>TTY_CAP) return -1;
    if(op>=TTY_STREAM_READ && op<=TTY_STREAM_POLL) return serve_stream(child,op,count,text);
    if((op==TTY_OUT || op==TTY_ERR) && count){
        if(!(child->allowed&(1u<<(op==TTY_OUT?NS_OUTPUT:NS_ERROR)))) return -1;
        HANDLE output=GetStdHandle(op==TTY_OUT?STD_OUTPUT_HANDLE:STD_ERROR_HANDLE);
        for(ULONG i=0;i<count;i++) text[i]=tty->bytes[i];
        int chars=MultiByteToWideChar(CP_UTF8,0,text,(int)count,wide,TTY_CAP);
        if(!chars || !WriteConsoleW(output,wide,(DWORD)chars,&n,NULL) || n!=(DWORD)chars) return -1;
        return (LONG)count;
    }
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
    if(op==TTY_GET && !count){tty->raw=(mode&ENABLE_LINE_INPUT)==0;return 0;}
    if(op!=TTY_READ || count!=TTY_CAP || !(mode&ENABLE_LINE_INPUT)) return -1;
    /* The shell gives the terminal to the group just after spawn. */
    for(int i=0;!ns_foreground((int)child->pi.dwProcessId);i++){
        if(i==20 || WaitForSingleObject(child->pi.hProcess,5)!=WAIT_TIMEOUT) return -1;
    }
    if(!ReadConsoleW(input,wide,TTY_CAP/3,&n,NULL)) return -1;
    if(!n || wide[0]==4 || wide[0]==26) return 0;
    if(n>=2 && wide[n-2]=='\r' && wide[n-1]=='\n') wide[--n-1]='\n';
    int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,(int)n,text,TTY_CAP,NULL,NULL);
    if(!bytes) return -1;
    for(int i=0;i<bytes;i++) tty->bytes[i]=text[i];
    return bytes;
}

DWORD ns_wait(Launch *child)
{
    HANDLE waits[]={child->pi.hProcess,child->request};
    for(;;){
        DWORD status=WaitForMultipleObjects(child->request?2:1,waits,FALSE,INFINITE);
        if(status==WAIT_OBJECT_0){
            DWORD code;
            return GetExitCodeProcess(child->pi.hProcess,&code)?code:125;
        }
        if(status!=WAIT_OBJECT_0+1) return 125;
        child->box->message.result=serve(child);
        if(!SetEvent(child->reply)) return 125;
    }
}
