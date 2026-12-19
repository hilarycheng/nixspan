/* A fixed test image. No command strings or arbitrary child paths cross this boundary. */
#include <windows.h>

typedef struct { DWORD parent,worker; HANDLE input,output; } Transfer;

#ifdef NATIVE
#include "internal.h"
#include "session.h"
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#undef environ
extern char **environ;

static int consume(void)
{
    if(environ[0] || fcntl(11,F_GETFD)!=-1 || errno!=EBADF) return 80;
    const char text[]="\u9999\u6e2f abc\n";
    char buf[sizeof text];
    size_t used=0;
    for(;;){
        struct pollfd p={0,POLLIN,0};
        if(poll(&p,1,5000)!=1 || !(p.revents&(POLLIN|POLLHUP))) return 81;
        ssize_t n=read(0,buf+used,sizeof buf-used);
        if(n<0) return 82;
        if(!n) break;
        used+=(size_t)n;
        if(used==sizeof buf) return 83;
    }
    return used==sizeof text-1 && !memcmp(buf,text,used)?37:38;
}

/* A fixed pipeline exercises the descriptor bridge independently of Fish's executor. */
static int pipeline(int input,int output)
{
    int middle[2];
    if(pipe(middle)) return 92;
    pid_t left=fork();
    if(left<0) return 93;
    if(!left){
        if(dup2(input,0)!=0 || dup2(middle[1],1)!=1 || close(middle[0]) || close(middle[1])) _exit(94);
        char *args[]={"cat",NULL};
        execve("./build/clang/sbase/cat.exe",args,environ);
        _exit(95);
    }
    pid_t right=fork();
    if(right<0) return 96;
    if(!right){
        if(dup2(middle[0],0)!=0 || dup2(output,1)!=1 || close(middle[0]) || close(middle[1])) _exit(97);
        char *args[]={"grep","\u9999\u6e2f",NULL};
        execve("./build/clang/sbase/grep.exe",args,environ);
        _exit(98);
    }
    if(close(middle[0]) || close(middle[1]) || close(input) || close(output)) return 99;
    int first,last;
    if(waitpid(left,&first,0)!=left || !WIFEXITED(first) || WEXITSTATUS(first)!=0 ||
       waitpid(right,&last,0)!=right || !WIFEXITED(last)) return 100;
    return WEXITSTATUS(last);
}

int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"consume")) return consume();
    volatile Transfer *t=open_session(L"NIXSPAN_PIPE",sizeof(Transfer));
    if(t->parent!=(DWORD)getppid() || t->worker!=(DWORD)getpid() ||
       unsetenv("NIXSPAN_PIPE") || rt_clean_handles()) return 84;
    HANDLE output=t->output;
    int fd=rt_receive_pipe(t->input,O_RDONLY);
    if(fd<0) return 85;
    if(fcntl(fd,F_GETFD)!=FD_CLOEXEC) return 86;
    if(output){
        int out=rt_receive_pipe(output,O_WRONLY);
        if(out<0 || fcntl(out,F_GETFD)!=FD_CLOEXEC) return 91;
        return pipeline(fd,out);
    }
    pid_t child=fork();
    if(child<0) return 87;
    if(!child){
        if(dup2(fd,0)!=0 || fcntl(fd,F_DUPFD_CLOEXEC,11)!=11 || close(fd)) _exit(88);
        char *args[]={"fish-bridge","consume",NULL};
        execve("./build/clang/native/fish-bridge.exe",args,environ);
        _exit(89);
    }
    int status;
    if(close(fd) || waitpid(child,&status,0)!=child || !WIFEXITED(status)) return 90;
    return WEXITSTATUS(status);
}
#else
#include <bcrypt.h>
#include <stdio.h>
#include <wchar.h>
#include "nt-launch.h"

/* Called only by the test's main thread. Always launch with inheritance disabled. */
int run_native_reader(HANDLE reader,HANDLE writer)
{
    HANDLE self=GetCurrentProcess(),image=INVALID_HANDLE_VALUE,section=NULL,job=NULL;
    WCHAR path[MAX_PATH],expected[MAX_PATH],name[80],mapping[180],env[224]={0};
    DWORD len=GetModuleFileNameW(NULL,path,MAX_PATH),flags;
    PROCESS_INFORMATION pi={0};
    BOOL joined=FALSE;
    Transfer *t=NULL;
    int result=-1;
    if(!len || len>=MAX_PATH || !wcsrchr(path,L'\\') || !ordinary(self,TRUE) ||
       GetFileType(reader)!=FILE_TYPE_PIPE || !GetHandleInformation(reader,&flags) ||
       (flags&HANDLE_FLAG_INHERIT)) return -1;
    if(writer && (GetFileType(writer)!=FILE_TYPE_PIPE || !GetHandleInformation(writer,&flags) ||
                  (flags&HANDLE_FLAG_INHERIT))) return -1;
    WCHAR *leaf=wcsrchr(path,L'\\')+1;
    if(wcscpy_s(leaf,MAX_PATH-(size_t)(leaf-path),L"native\\fish-bridge.exe")) return -1;
    len=GetFullPathNameW(L"build\\clang\\native\\fish-bridge.exe",MAX_PATH,expected,NULL);
    if(!len || len>=MAX_PATH || _wcsicmp(path,expected)) return -1;
    image=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(image==INVALID_HANDLE_VALUE) return -1;
    ULONGLONG rnd[2];
    if(BCryptGenRandom(NULL,(BYTE *)rnd,sizeof rnd,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
       swprintf_s(name,80,L"Local\\NixPipe%016llX%016llX",rnd[0],rnd[1])<0 ||
       !local_section_path(mapping,ARRAYSIZE(mapping),name) ||
       swprintf_s(env,ARRAYSIZE(env),L"NIXSPAN_PIPE=%ls",mapping)<0) goto done;
    section=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(Transfer),name);
    if(!section || GetLastError()==ERROR_ALREADY_EXISTS) goto done;
    t=MapViewOfFile(section,FILE_MAP_WRITE,0,0,sizeof(Transfer));
    job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit=writer?5:3;
    if(!t || !job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits) ||
       !create_nt(&pi,path,env,L"fish-bridge") || !owned_image(&pi,path) ||
       !ordinary(pi.hProcess,FALSE) || !AssignProcessToJobObject(job,pi.hProcess)) goto done;
    joined=TRUE;
    t->parent=GetCurrentProcessId();
    t->worker=pi.dwProcessId;
    HANDLE input;
    if(!DuplicateHandle(self,reader,pi.hProcess,&input,0,FALSE,DUPLICATE_SAME_ACCESS)) goto done;
    t->input=input;
    if(writer && !DuplicateHandle(self,writer,pi.hProcess,&t->output,0,FALSE,DUPLICATE_SAME_ACCESS)) goto done;
    DWORD code;
    if(ResumeThread(pi.hThread)==1 && WaitForSingleObject(pi.hProcess,15000)==WAIT_OBJECT_0 &&
       GetExitCodeProcess(pi.hProcess,&code) && code<=255) result=(int)code;
done:
    if(pi.hProcess && !joined) TerminateProcess(pi.hProcess,125);
    if(job) CloseHandle(job);
    if(pi.hProcess){
        WaitForSingleObject(pi.hProcess,3000);
        CloseHandle(pi.hProcess);
    }
    if(pi.hThread) CloseHandle(pi.hThread);
    if(t) UnmapViewOfFile(t);
    if(section) CloseHandle(section);
    CloseHandle(image);
    return result;
}
#endif
