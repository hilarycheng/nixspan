/* Build twice. The host times a ready worker through exit. The Native
   child times only the POSIX calls, with setup and reporting excluded. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LOOKUPS=32, LINE=1024 };
typedef struct { long long stat,lstat,line; } Timings;

#ifdef NATIVE
#include <sys/stat.h>
#include <unistd.h>
__declspec(dllimport) long __stdcall NtQueryPerformanceCounter(long long *,long long *);

int main(int argc,char **argv)
{
    if(argc!=2 || !getenv(argv[1]) || strcmp(getenv(argv[1]),"value=0123456789")) return 1;
    if(!strcmp(argv[0],"empty")) return 0;
    Timings t;
    long long start,end;
    for(int k=0;k<2;k++){
        struct stat st;
        if(NtQueryPerformanceCounter(&start,NULL)) return 2;
        for(int j=0;j<LOOKUPS;j++){
            if((k?lstat("sample",&st):stat("sample",&st)) ||
               !S_ISREG(st.st_mode) || (st.st_mode&0100)) return 3;
        }
        if(NtQueryPerformanceCounter(&end,NULL)) return 4;
        if(k) t.lstat=end-start;
        else t.stat=end-start;
    }
    int fd[2];
    char data[LINE],out[LINE+1];
    memset(data,'a',LINE);
    data[LINE-1]='\n';
    if(pipe(fd) || write(fd[1],data,LINE)!=LINE || close(fd[1])) return 5;
    FILE *f=fdopen(fd[0],"r");
    if(!f || NtQueryPerformanceCounter(&start,NULL) || !fgets(out,sizeof out,f) ||
       NtQueryPerformanceCounter(&end,NULL) || memcmp(data,out,LINE) || out[LINE] || fclose(f)) return 6;
    t.line=end-start;
    return write(1,&t,sizeof t)==sizeof t?0:7;
}
#else
#include <windows.h>
#include "win32-launch.h"

int ns_foreground(int pid){return pid>0;}

static long long tick(void)
{
    LARGE_INTEGER time;
    if(!QueryPerformanceCounter(&time)) exit(1);
    return time.QuadPart;
}

int main(void)
{
    LARGE_INTEGER hz;
    WCHAR cwd[MAX_PATH];
    DWORD n=GetCurrentDirectoryW(MAX_PATH,cwd);
    if(!n || n>=MAX_PATH || !QueryPerformanceFrequency(&hz) || ns_session()!=1) return 1;
    double us=1000000.0/hz.QuadPart;
    static WCHAR entries[128][40];
    static const WCHAR *env[129];
    for(int i=0;i<128;i++)
        if(swprintf_s(entries[i],40,L"KEY%d=value=0123456789",i)<0) return 2;
    puts("sample,variables,work,prewarm_us,bind_us,dispatch_to_exit_us,stat_us,lstat_us,fgets_us");
    for(int i=-10;i<99;i++) for(int k=0;k<3;k++){
        int mode=(i+12+k)%3,count=mode?128:8;
        for(int j=0;j<count;j++) env[j]=entries[j];
        env[count]=NULL;
        const WCHAR *args[]={mode==2?L"io":L"empty",mode?L"KEY127":L"KEY7",NULL};
        HANDLE r,w;
        if(!CreatePipe(&r,&w,NULL,4096)) return 3;
        NsFd fds[]={{0},{NS_WRITER,w}};
        long long start=tick();
        Launch *child=ns_prewarm(L"execution");
        long long ready=tick();
        if(!child) return 4;
        int pid=ns_bind_warm(child,args,env,cwd,fds,2);
        long long bound=tick();
        if(pid<=0 || !CloseHandle(w) || !ns_resume(child,pid) || ns_wait(child)) return 5;
        long long end=tick();
        ns_release(child);
        Timings t={0};
        if(mode==2 && (!ReadFile(r,&t,sizeof t,&n,NULL) || n!=sizeof t)) return 6;
        CloseHandle(r);
        if(i>=0) printf("%d,%d,%s,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n",i,count,
            mode==2?"io":"empty",(ready-start)*us,(bound-ready)*us,(end-ready)*us,
            t.stat*us/LOOKUPS,t.lstat*us/LOOKUPS,t.line*us);
    }
    return 0;
}
#endif
