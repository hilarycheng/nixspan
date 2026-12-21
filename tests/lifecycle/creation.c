#include "win32-launch.c"

int ns_foreground(int pid){(void)pid;return 0;}

static int sample(const WCHAR *dir,LaunchUser *owner,int round,int slot)
{
    WCHAR path[MAX_PATH],line[]=L"\"nxgit\"",env[2]={0};
    if(swprintf_s(path,ARRAYSIZE(path),L"%ls\\slot%d\\nxgit.exe",dir,slot)<0) return 1;
    HANDLE file=lock_path(path,FALSE);
    if(!file || !compatible_image(file,IMAGE_SUBSYSTEM_NATIVE,FALSE)) return 2;
    HANDLE job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    if(!job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits)) return 3;
    PROCESS_INFORMATION pi={0};
    LARGE_INTEGER start,created,resume,ended;
    if(!QueryPerformanceCounter(&start)) return 4;
    NTSTATUS status=start_native_at(&pi,path,env,line,NULL,dir);
    QueryPerformanceCounter(&created);
    if(status<0 || !owned_image(&pi,path) || !ordinary_user(owner,pi.hProcess,FALSE)) return 5;
    if(!AssignProcessToJobObject(job,pi.hProcess)){
        TerminateProcess(pi.hProcess,125);
        return 6;
    }
    BOOL member=FALSE;
    if(!IsProcessInJob(pi.hProcess,job,&member) || !member) return 7;
    QueryPerformanceCounter(&resume);
    if(ResumeThread(pi.hThread)!=1 || WaitForSingleObject(pi.hProcess,30000)!=WAIT_OBJECT_0) return 8;
    QueryPerformanceCounter(&ended);
    DWORD code;
    if(!GetExitCodeProcess(pi.hProcess,&code) || code!=129) return 9;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(job);
    CloseHandle(file);
    long long inner=0;
#ifdef NX_LIFE_HOST
    if(life_before_create<start.QuadPart || life_after_create<=life_before_create ||
       life_after_create>created.QuadPart) return 10;
    inner=life_after_create-life_before_create;
#endif
    printf("%d,%d,%lld,%lld,%lld,%lld,%lld\n",round,slot,start.QuadPart,
           created.QuadPart-start.QuadPart,inner,resume.QuadPart-created.QuadPart,
           ended.QuadPart-resume.QuadPart);
    return 0;
}

int main(void)
{
    LaunchUser owner={0};
    WCHAR dir[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,dir,ARRAYSIZE(dir));
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) || !n || n>=ARRAYSIZE(dir) ||
       !ordinary_user(&owner,GetCurrentProcess(),TRUE)) return 11;
    WCHAR *leaf=wcsrchr(dir,L'\\');
    if(!leaf) return 12;
    *leaf=0;
    HANDLE lock=lock_path(dir,TRUE);
    LARGE_INTEGER freq;
    if(!lock || !QueryPerformanceFrequency(&freq) || !freq.QuadPart) return 13;
    printf("%lld\n",freq.QuadPart);
    static const int order[][4]={{0,1,3,2},{1,2,0,3},{2,3,1,0},{3,0,2,1}};
    for(int i=0;i<24;i++) for(int j=0;j<4;j++){
        int slot=order[i%4][j];
        int rc=sample(dir,&owner,i,slot);
        if(rc){fprintf(stderr,"slot %d, stage %d\n",slot,rc);return rc;}
    }
    CloseHandle(lock);
    return 0;
}
