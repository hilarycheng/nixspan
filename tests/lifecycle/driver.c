#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static long long now(void)
{
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)) exit(120);
    return (long long)t.tv_sec*1000000000+t.tv_nsec;
}

static int run(int index,int mode)
{
    char *args[]={"./empty",NULL};
    char *env[]={"LC_ALL=C",NULL};
    pid_t child;
    long long begin=now();
    if(mode==0){
        if(posix_spawn(&child,args[0],NULL,NULL,args,env)) return 2;
    }else{
        child=fork();
        if(!child){
            execve(args[0],args,env);
            _exit(126);
        }
    }
    long long created=now();
    int status;
    if(child<=0 || waitpid(child,&status,0)!=child || !WIFEXITED(status) || WEXITSTATUS(status)) return 3;
    long long end=now();
    if(index>=0) printf("%s,%d,0,%lld,0,%lld,0\n",mode?"fork_exec":"spawn",index,
                        created-begin,end-created);
    return 0;
}

int main(void)
{
    if(!getuid() || !geteuid()) return 1;
    puts("1000000000");
    for(int i=-10;i<99;i++) for(int j=0;j<2;j++)
        if(run(i,(i+j+12)%2)) return 4;
    return 0;
}
#else
#include "win32-launch.c"
int ns_foreground(int pid){(void)pid;return 0;}

static int run(int index,int mode,const WCHAR *dir,LaunchUser *owner)
{
    static const WCHAR *const files[]={L"tiny.exe",L"empty.exe",L"win.exe"};
    static const char *const names[]={"nt_tiny","nt_runtime","win32"};
    WCHAR path[MAX_PATH],line[MAX_PATH+3],env[2]={0,0};
    if(swprintf_s(path,ARRAYSIZE(path),L"%ls\\%ls",dir,files[mode])<0 ||
       swprintf_s(line,ARRAYSIZE(line),L"\"%ls\"",path)<0) return 2;
    HANDLE image=lock_path(path,FALSE);
    if(!image || !compatible_image(image,mode==2?IMAGE_SUBSYSTEM_WINDOWS_CUI:IMAGE_SUBSYSTEM_NATIVE,FALSE))
        return 3;
    HANDLE job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    if(!job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits)) return 4;
    PROCESS_INFORMATION pi={0};
    STARTUPINFOW si={.cb=sizeof si};
    long long begin=life_now();
    if(mode==2){
        if(!CreateProcessW(path,line,NULL,NULL,FALSE,CREATE_NO_WINDOW|CREATE_UNICODE_ENVIRONMENT|
             CREATE_SUSPENDED,env,dir,&si,&pi)) return 5;
    }else if(start_native(&pi,path,env,line,NULL)<0) return 6;
    long long created=life_now();
    if(!owned_image(&pi,path) || !ordinary_user(owner,pi.hProcess,FALSE)) return 7;
    if(!AssignProcessToJobObject(job,pi.hProcess)){
        TerminateProcess(pi.hProcess,125);
        return 8;
    }
    long long resume=life_now();
    if(ResumeThread(pi.hThread)!=1 || WaitForSingleObject(pi.hProcess,30000)!=WAIT_OBJECT_0) return 9;
    long long end=life_now();
    DWORD code;
    if(!GetExitCodeProcess(pi.hProcess,&code) || code) return 10;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(job);
    CloseHandle(image);
    long long done=life_now();
    if(index>=0) printf("%s,%d,%lld,%lld,%lld,%lld,%lld\n",names[mode],index,
        mode==2?0:life_before_create-begin,mode==2?created-begin:life_after_create-life_before_create,
        resume-(mode==2?created:life_after_create),end-resume,done-end);
    return 0;
}

int main(void)
{
    LaunchUser owner={0};
    WCHAR path[MAX_PATH];
    DWORD len=GetModuleFileNameW(NULL,path,ARRAYSIZE(path));
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) ||
       !ordinary_user(&owner,GetCurrentProcess(),TRUE) || !len || len>=ARRAYSIZE(path)) return 11;
    WCHAR *suffix=wcsrchr(path,L'\\');
    if(!suffix) return 12;
    *suffix=0;
    HANDLE dir=lock_path(path,TRUE);
    LARGE_INTEGER frequency;
    if(!dir || !QueryPerformanceFrequency(&frequency)) return 13;
    printf("%lld\n",frequency.QuadPart);
    for(int i=-10;i<99;i++) for(int j=0;j<3;j++){
        int rc=run(i,(i+j+12)%3,path,&owner);
        if(rc){fprintf(stderr,"stage %d, error %lu\n",rc,GetLastError());return rc;}
    }
    CloseHandle(dir);
    return 0;
}
#endif
