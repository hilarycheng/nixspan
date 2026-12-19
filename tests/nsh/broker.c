#include "terminal.h"
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>
#include "nt-launch.h"

Terminal *term;
static HANDLE job,section,request,reply,locks[5];
static PROCESS_INFORMATION pi;
static BOOL verified,joined;
static WCHAR path[MAX_PATH],env[768],root[MAX_PATH],consoleLine[LINE+2];
static char input[LINE];
static HANDLE stdinHandle;
static BOOL consoleInput;
static int verbose;
static LARGE_INTEGER freq;

static void cleanup(void)
{
    if(verified && !joined && WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT)
        TerminateProcess(pi.hProcess,125);
    if(job) CloseHandle(job);
    if(verified) WaitForSingleObject(pi.hProcess,3000);
    if(pi.hProcess) CloseHandle(pi.hProcess);
    if(pi.hThread) CloseHandle(pi.hThread);
    if(term) UnmapViewOfFile(term);
    if(section) CloseHandle(section);
    if(request) CloseHandle(request);
    if(reply) CloseHandle(reply);
    for(unsigned i=0;i<ARRAYSIZE(locks);++i)
        if(locks[i] && locks[i]!=INVALID_HANDLE_VALUE) CloseHandle(locks[i]);
}
static int response(DWORD limit)
{
    HANDLE waits[]={reply,pi.hProcess};
    DWORD r=WaitForMultipleObjects(2,waits,FALSE,limit);
    if(r==WAIT_OBJECT_0) return 1;
    DWORD code=0;
    if(r==WAIT_OBJECT_0+1 && GetExitCodeProcess(pi.hProcess,&code))
        print_utf8(stderr,"nsh: Core exited with 0x%08lX\n",code);
    else print_utf8(stderr,"nsh: Core wait timed out or failed %lu\n",r);
    return 0;
}
static int setup(int clone,int check,const WCHAR *search)
{
    DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH);
    if(!n || n>=MAX_PATH-32 || !wcsrchr(path,L'\\')) return 0;
    WCHAR *leaf=wcsrchr(path,L'\\')+1;
    const WCHAR *images[]={L"empty.exe",L"true.exe",L"send.exe",L"recv.exe",L"core.exe"};
    for(unsigned i=0;i<ARRAYSIZE(images);++i) {
        if(swprintf_s(leaf,MAX_PATH-(size_t)(leaf-path),L"native\\%ls",images[i])<0) return 0;
        locks[i]=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(locks[i]==INVALID_HANDLE_VALUE) return 0;
    }
    WCHAR name[96];
    ULONGLONG rnd[2];
    if(BCryptGenRandom(NULL,(BYTE *)rnd,sizeof(rnd),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0) return 0;
    swprintf_s(name,96,L"Local\\Nsh%016llX%016llX",rnd[0],rnd[1]);
    section=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(Terminal),name);
    if(!section || GetLastError()==ERROR_ALREADY_EXISTS) return 0;
    term=MapViewOfFile(section,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(Terminal));
    request=CreateEventW(NULL,FALSE,FALSE,NULL);
    reply=CreateEventW(NULL,FALSE,FALSE,NULL);
    job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim={0};
    lim.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    lim.BasicLimitInformation.ActiveProcessLimit=8;
    if(!term || !request || !reply || !job ||
       !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&lim,sizeof(lim))) return 0;
    WCHAR cwd[LINE];
    DWORD len=GetCurrentDirectoryW(LINE,cwd);
    if(!len || len>=LINE) return 0;
    if(len>=2 && cwd[1]==L':'){
        cwd[1]=(cwd[0]>=L'A' && cwd[0]<=L'Z')?(WCHAR)(cwd[0]+32):cwd[0];
        cwd[0]=L'/';
    }
    for(DWORD i=0;i<len;++i) if(cwd[i]==L'\\') cwd[i]=L'/';
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,cwd,-1,term->cwd,LINE,NULL,NULL)) return 0;
    UINT sys=GetSystemWindowsDirectoryW(root,MAX_PATH);
    WCHAR mapping[180];
    if(!sys || sys>=MAX_PATH || !local_section_path(mapping,ARRAYSIZE(mapping),name) ||
       swprintf_s(env,768,L"NSH_SESSION=%ls%cSystemRoot=%ls",mapping,0,root)<0) return 0;
    if(!create_nt(&pi,path,env,NULL)) return 0;
    verified=owned_image(&pi,path);
    if(!verified || !ordinary(pi.hProcess,FALSE) || !AssignProcessToJobObject(job,pi.hProcess)) return 0;
    joined=TRUE;
    BOOL inside=FALSE;
    if(!IsProcessInJob(pi.hProcess,job,&inside) || !inside) return 0;
    if(search && !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,search,-1,
        term->search,LINE,NULL,NULL)) return 0;
    term->signature=SIGNATURE;term->owner=GetCurrentProcessId();term->worker=pi.dwProcessId;
    term->clone=clone;term->check=check;
    if(!DuplicateHandle(GetCurrentProcess(),request,pi.hProcess,&term->request,SYNCHRONIZE,FALSE,0) ||
       !DuplicateHandle(GetCurrentProcess(),reply,pi.hProcess,&term->reply,EVENT_MODIFY_STATE,FALSE,0) ||
       ResumeThread(pi.hThread)!=1) return 0;
    return response(10000);
}

static int wide_input(const WCHAR *s)
{
    return WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,input,LINE,NULL,NULL)!=0;
}
static int next_line(void)
{
    if(consoleInput) {
        DWORD n;
        if(!ReadConsoleW(stdinHandle,consoleLine,LINE+1,&n,NULL) || !n || consoleLine[0]==26) return 0;
        if(n==LINE+1 && consoleLine[n-1]!=L'\n'){
            do {
                if(!ReadConsoleW(stdinHandle,consoleLine,LINE+1,&n,NULL)) break;
            } while(n && consoleLine[n-1]!=L'\n');
            return -1;
        }
        while(n && (consoleLine[n-1]==L'\n' || consoleLine[n-1]==L'\r')) --n;
        consoleLine[n]=0;
        return wide_input(consoleLine)?1:-1;
    }
    int c,bad=0;
    size_t len=0;
    while((c=getchar())!=EOF && c!='\n'){
        if(!c || len>=LINE-1) bad=1;
        else input[len++]=(char)c;
    }
    if(c==EOF && !len && !bad) return 0;
    if(len && input[len-1]=='\r') --len;
    input[len]=0;
    return !bad && MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input,-1,NULL,0)?1:-1;
}
static int execute(void)
{
    size_t len=strlen(input);
    memcpy(term->line,input,len+1);
    term->len=(DWORD)len;term->used[0]=term->used[1]=0;
    LARGE_INTEGER a,b;
    QueryPerformanceCounter(&a);
    if(!SetEvent(request) || !response(30000)) return 0;
    QueryPerformanceCounter(&b);
    for(int i=0;i<2;++i){
        DWORD n=term->used[i];
        if(n>=CAP) return 0;
        if(!n) continue;
        FILE *stream=i?stderr:stdout;
        HANDLE handle=GetStdHandle(i?STD_ERROR_HANDLE:STD_OUTPUT_HANDLE);
        DWORD mode;
        if(GetConsoleMode(handle,&mode)){
            static WCHAR data[CAP];
            int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,term->out[i],(int)n,data,CAP);
            DWORD written;
            if(!chars || !WriteConsoleW(handle,data,(DWORD)chars,&written,NULL) || written!=(DWORD)chars) return 0;
        } else if(fwrite(term->out[i],1,n,stream)!=n || fflush(stream)) return 0;
    }
    if(verbose){
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION usage={0};
        print_utf8(stderr,"PID %lu rc=%d %.3f ms",pi.dwProcessId,term->status,
                   1000.0*(b.QuadPart-a.QuadPart)/freq.QuadPart);
        if(QueryInformationJobObject(job,JobObjectExtendedLimitInformation,&usage,sizeof usage,NULL))
            print_utf8(stderr," job_peak_commit=%zu KiB",usage.PeakJobMemoryUsed/1024);
        print_utf8(stderr,"\n");
    }
    return 1;
}
int wmain(int argc,WCHAR **argv)
{
    const WCHAR *search=NULL;
    int clone=0,check=0,k=1;
    for(;k<argc;++k){
        if(!wcscmp(argv[k],L"--fork")) clone=1;
        else if(!wcscmp(argv[k],L"--path") && k+1<argc && !search) search=argv[++k];
        else if(!wcscmp(argv[k],L"--verbose")) verbose=1;
        else break;
    }
    int once=k+2==argc && !wcscmp(argv[k],L"-c");
    check=k+1==argc && !wcscmp(argv[k],L"--check");
    if(!once && !check && k!=argc) {
        print_utf8(stderr,"Usage: nsh [--fork] [--verbose] [--path directory] [-c \"command\" | --check]\n");
        return 2;
    }
    if(once && !wide_input(argv[k+1])) return 2;
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) || !ordinary(GetCurrentProcess(),TRUE)){
        print_utf8(stderr,"nsh: Use a standard account without elevation\n");return 3;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    QueryPerformanceFrequency(&freq);
    if(atexit(cleanup)!=0 || !setup(clone,check,search)){
        print_utf8(stderr,"nsh: Initialization failed %lu\n",GetLastError());return 125;
    }
    DWORD mode;
    stdinHandle=GetStdHandle(STD_INPUT_HANDLE);
    consoleInput=GetConsoleMode(stdinHandle,&mode);
    if(!consoleInput && !once && !check) _setmode(_fileno(stdin),_O_BINARY);
    int prompt=!once && !check && consoleInput && GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE),&mode);
    int done=once||check;
    for(;;){
        if(!done){
            if(prompt) print_utf8(stderr,"nsh$ ");
            int state=next_line();
            if(state<0){print_utf8(stderr,"nsh: Input too long or invalid encoding\n");continue;}
            if(!state){strcpy_s(input,LINE,"exit");done=1;}
        }
        term->exit_now=done;
        if(!execute()) return 125;
        if(term->exit_now) break;
    }
    DWORD code;
    if(WaitForSingleObject(pi.hProcess,5000)!=WAIT_OBJECT_0 || !GetExitCodeProcess(pi.hProcess,&code) ||
       code!=(DWORD)term->status) return 125;
    if(check) {
        if(code) print_utf8(stderr,"POSIX API test failed at %lu\n",code);
        else print_utf8(stdout,"POSIX API tests passed\n");
    }
    return (int)code;
}
