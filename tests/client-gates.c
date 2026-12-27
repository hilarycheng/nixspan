/* A local pipe address alone must never authorize an adapter. Exercise
   actual connecting processes, including a console PE with a matching name. */
#include <windows.h>
#include <stddef.h>
#include <stdio.h>
#include <wchar.h>
#include "core/client-host.h"
#include "core/nt-client.h"

int ns_foreground(int pid)
{
    (void)pid;
    ExitProcess(4);
}

static int outsider(const WCHAR *suffix)
{
    WCHAR name[80];
    if(wcslen(suffix)!=32 || wcsspn(suffix,L"0123456789abcdef")!=32 ||
       swprintf_s(name,ARRAYSIZE(name),L"\\\\.\\pipe\\NixSpan-%ls",suffix)<0) return 1;
    HANDLE h=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,
                         SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,NULL);
    if(h==INVALID_HANDLE_VALUE) return 2;
    BYTE data[16];
    DWORD n;
    BOOL read=ReadFile(h,data,sizeof data,&n,NULL);
    DWORD error=GetLastError();
    CloseHandle(h);
    return !read && (error==ERROR_BROKEN_PIPE || error==ERROR_PIPE_NOT_CONNECTED || error==ERROR_NO_DATA)?0:3;
}

static BOOL denied(ClientHost *host,const ClientKey *key,const WCHAR *path,HANDLE job)
{
    WCHAR args[64]=L"client-gates ";
    client_suffix(args+wcslen(args),key);
    STARTUPINFOW si={0};
    PROCESS_INFORMATION pi={0};
    si.cb=sizeof si;
    if(!CreateProcessW(path,args,NULL,NULL,FALSE,CREATE_SUSPENDED,NULL,NULL,&si,&pi)) return FALSE;
    DWORD code=1;
    BOOL ok=FALSE;
    HANDLE waits[MAXIMUM_WAIT_OBJECTS];
    DWORD count=client_host_collect(host,waits);
    if(count==1 && (!job || AssignProcessToJobObject(job,pi.hProcess)) && ResumeThread(pi.hThread)==1 &&
       WaitForSingleObject(waits[0],15000)==WAIT_OBJECT_0 && client_host_step(host,waits[0]) &&
       WaitForSingleObject(pi.hProcess,15000)==WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess,&code))
        ok=code==0;
    if(!ok) TerminateProcess(pi.hProcess,5);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

/* Exercise the host parser without launching any program or using real
   file descriptors. In particular, the struct may have tail padding. */
static BOOL packets(const ClientHost *host)
{
    static ClientRequest r;
    const DWORD bytes=offsetof(ClientRequest,line)+sizeof L"\"nc\"";
    const DWORD largest=offsetof(ClientRequest,line)+sizeof r.line;
    DWORD n=GetCurrentDirectoryW(CLIENT_PATH,r.cwd);
    if(!n || n>=CLIENT_PATH) return FALSE;
    for(unsigned i=0;i<3;i++) r.kind[i]=CLIENT_NUL;
    wcscpy_s(r.line,CLIENT_UNITS,L"\"nc\"");
    if(client_command("/bin/more") || !client_command("/bin/nc") || !client_command("/bin/telnet.exe") ||
       !client_command("/bin/groff") || !client_command("/bin/preconv.exe") ||
       client_command("/bin/groff.x") || client_command("/tmp/groff.exe") ||
       client_command("/bin/curl.exe.old") || client_command("nc") ||
       !client_host_request(host,0,&r,bytes) || client_host_request(host,1,&r,bytes) ||
       client_host_request(host,ARRAYSIZE(client_names),&r,bytes)) return FALSE;
    for(DWORD length=0;length<bytes;length++)
        if(client_host_request(host,0,&r,length)) return FALSE;
    if(client_host_request(host,0,&r,bytes+2) || client_host_request(host,0,&r,MAXDWORD)) return FALSE;
    r.streams[0]=(HANDLE)(LONG_PTR)4;
    if(client_host_request(host,0,&r,bytes)) return FALSE;
    r.kind[0]=NS_WRITER;
    if(client_host_request(host,0,&r,bytes)) return FALSE;
    r.kind[0]=NS_READER;
    r.streams[0]=INVALID_HANDLE_VALUE;
    if(client_host_request(host,0,&r,bytes)) return FALSE;
    r.streams[0]=NULL;
    r.kind[0]=NS_INPUT;
    if(client_host_request(host,0,&r,bytes)) return FALSE; /* No console capability. */
    r.kind[0]=CLIENT_NUL;
    WCHAR drive=r.cwd[0];
    r.cwd[0]=drive==L'X' || drive==L'x'?L'Y':L'X';
    if(!client_host_request(host,0,&r,bytes)) return FALSE;
    r.cwd[0]=L'1';
    if(client_host_request(host,0,&r,bytes)) return FALSE;
    r.cwd[0]=drive;
    for(unsigned i=4;i<CLIENT_UNITS;i++) r.line[i]='x';
    r.line[CLIENT_UNITS-1]=0;
    if(client_host_request(host,0,&r,largest)) return FALSE; /* Missing argv separator. */
    r.line[4]=' ';
    if(!client_host_request(host,0,&r,largest) || client_host_request(host,0,&r,largest+2)) return FALSE;
    r.line[CLIENT_UNITS-1]='x';
    if(client_host_request(host,0,&r,largest)) return FALSE;
    for(unsigned i=0;i<CLIENT_PATH;i++) r.cwd[i]='x';
    r.line[4]=0;
    return !client_host_request(host,0,&r,bytes);
}

int wmain(int argc,WCHAR **argv)
{
    if(argc==2) return outsider(argv[1]);
    if(argc!=1 || !CreateDirectoryW(L"bin",NULL) ||
       !CopyFileW(L"client-gates.exe",L"bin\\nc.exe",TRUE)) return 6;
    WCHAR path[MAX_PATH];
    DWORD size=GetFullPathNameW(L"..\\bin\\nc.exe",MAX_PATH,path,NULL);
    if(!size || size>=MAX_PATH || !ns_native_adapter(path)) return 9;
    size=GetFullPathNameW(L"bin\\nc.exe",MAX_PATH,path,NULL);
    if(!size || size>=MAX_PATH || ns_native_adapter(path)) return 9;
    puts("PASS Native adapter image accepted and same-name console image rejected");
    HANDLE job=CreateJobObjectW(NULL,NULL),streams[3]={0};
    if(!job) return 7;
    ClientKey key={0};
    key.nonce[0]=1;
    if(client_host_open(job,0,streams,&key) || !client_host_key(&key)) return 8;
    ClientHost *host=client_host_open(job,0,streams,&key);
    BOOL ok=host && packets(host);
    LaunchUser identity={0};
    BOOL ordinary=ordinary_user(&identity,GetCurrentProcess(),TRUE);
    if(ok){
        puts("PASS client request lengths, command binding, stream direction and directory limits");
        ok=denied(host,&key,L"bin\\nc.exe",NULL) && denied(host,&key,L"client-gates.exe",job) &&
           denied(host,&key,L"bin\\nc.exe",job);
    }
    if(host) client_host_close(host);
    CloseHandle(job);
    if(!ok) return 8;
    if(!ordinary){
        puts("Client connections refused, ordinary Windows token required to distinguish admission checks");
        return 77;
    }
    puts("PASS client broker rejects outside job, wrong image name and non-Native adapter");
    return 0;
}
