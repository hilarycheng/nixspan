#define NX_PROMPT_POOL
#define NX_SHARED_HOST
#include <windows.h>
#include <sddl.h>
#include <psapi.h>

static HANDLE group_job;
static PSECURITY_DESCRIPTOR private_acl;
BOOL shared_connected(HANDLE);

static BOOL shared_enroll(const PROCESS_INFORMATION *pi)
{
    return SetKernelObjectSecurity(pi->hProcess,DACL_SECURITY_INFORMATION,private_acl) &&
        SetKernelObjectSecurity(pi->hThread,DACL_SECURITY_INFORMATION,private_acl) &&
        AssignProcessToJobObject(group_job,pi->hProcess);
}

#include "win32-launch.c"

int ns_foreground(int pid){return pid>0;}

#include "lease.h"
#include "pane.h"
static HANDLE pinned_image;
static WCHAR executable[MAX_PATH];

BOOL pool_start(DWORD capacity)
{
    if(!capacity || capacity>64 || ns_session()!=1 ||
       BCryptGenRandom(NULL,session_key,sizeof session_key,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
       swprintf_s(executable,MAX_PATH,L"%ls\\bin\\nxworker.exe",session.entry[0].base)<0) return FALSE;
    pinned_image=lock_path(executable,FALSE);
    if(!pinned_image || !verified_pe(pinned_image,IMAGE_SUBSYSTEM_NATIVE,FALSE)) return FALSE;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;RC;;;OW)",
       SDDL_REVISION_1,&private_acl,NULL)) return FALSE;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info={0};
    info.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_ACTIVE_PROCESS|
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    info.BasicLimitInformation.ActiveProcessLimit=64;
    if(pool_memory_bytes){
        info.BasicLimitInformation.LimitFlags|=JOB_OBJECT_LIMIT_JOB_MEMORY;
        info.JobMemoryLimit=pool_memory_bytes;
    }
    group_job=CreateJobObjectW(NULL,NULL);
    return group_job && SetInformationJobObject(group_job,JobObjectExtendedLimitInformation,&info,sizeof info);
}

void pool_end(void)
{
    if(group_job) CloseHandle(group_job);
    sweep(TRUE);
    if(pinned_image) CloseHandle(pinned_image);
    if(private_acl) LocalFree(private_acl);
}

BOOL pool_alive(const Launch *c)
{
    DWORD n;
    BOOL joined;
    return c && warm_owned((Launch *)c,executable) &&
        IsProcessInJob(ns_process(c),group_job,&joined) && joined &&
        GetProcessHandleCount(ns_process(c),&n) && n<=96;
}

BOOL pool_usage(const Launch *c,ULONGLONG usage[3])
{
    HANDLE h=c?ns_process(c):GetCurrentProcess();
    DWORD count;
    PROCESS_MEMORY_COUNTERS_EX m={.cb=sizeof m};
    if(!h || !GetProcessHandleCount(h,&count) ||
       !K32GetProcessMemoryInfo(h,(PROCESS_MEMORY_COUNTERS *)&m,sizeof m)) return FALSE;
    usage[0]=m.PrivateUsage;
    usage[1]=m.WorkingSetSize;
    usage[2]=count;
    return TRUE;
}

Launch *pool_create(void)
{
    DWORD n;
    MEMORYSTATUSEX mem={.dwLength=sizeof mem};
    if(!GlobalMemoryStatusEx(&mem) || mem.ullAvailPhys<512ULL*1024*1024 ||
       mem.ullAvailPageFile<512ULL*1024*1024 ||
       !GetProcessHandleCount(GetCurrentProcess(),&n) || n>2048) return NULL;
    Launch *c=ns_prewarm(L"nxworker");
    if(pool_alive(c)) return c;
    ns_release(c);
    return NULL;
}

static BOOL bind_query(Launch *c,DWORD op,const WCHAR *cwd,HANDLE write)
{
    NxToolMailbox *box=(NxToolMailbox *)c->box;
    if(!pin_tool(L"git",&c->tool_exe,&c->tool_dll) || wcscpy_s(c->permit,65,L"git")) return FALSE;
    box->caller=GetCurrentProcessId();
    const WCHAR *args[16]={L"git"};
    const WCHAR *env[]={L"HOME=/home",L"PATH=/bin",L"GIT_CONFIG_NOSYSTEM=1",
        L"GIT_CONFIG_GLOBAL=/dev/null",L"GIT_OPTIONAL_LOCKS=0",L"GIT_TERMINAL_PROMPT=0",
        L"GIT_NO_REPLACE_OBJECTS=1",L"GIT_NO_LAZY_FETCH=1",L"NIXSPAN_PROMPT_POOL=1",NULL};
    WCHAR text[192];
    if(op>=ARRAYSIZE(prompt_args) || wcscpy_s(text,ARRAYSIZE(text),prompt_args[op])) return FALSE;
    size_t used=1;
    for(WCHAR *p=text;*p;){
        if(*p++!='"' || used>=ARRAYSIZE(args)-1) return FALSE;
        args[used++]=p;
        p=wcschr(p,'"');
        if(!p) return FALSE;
        *p++=0;
        if(*p && *p++!=' ') return FALSE;
    }
    NsMounts mounts=session;
    NsMount root;
    if(!prompt_repository(cwd,NULL,&root,&c->marker,&c->repo)) return FALSE;
    size_t n=wcslen(root.base);
    if(wcsncmp(cwd,root.base,n) || (cwd[n] && cwd[n]!='\\')) return FALSE;
    const WCHAR *sub=cwd+n+(cwd[n]!=0);
    if(!_wcsnicmp(sub,L".git",4) && (!sub[4] || sub[4]=='\\')) return FALSE;
    int matched;
    if(ns_find(&mounts,cwd,1,&matched)<0){
        if(mounts.count>=NS_MOUNTS) return FALSE;
        mounts.entry[mounts.count++]=root;
    }
    NsFd fds[]={{0},{NS_WRITER,write}};
    return bind_warm_at(c,args,env,cwd,fds,2,&mounts)>0;
}

DWORD pool_execute(Launch *c,HANDLE pipe,DWORD op,const WCHAR *cwd,BYTE *data,DWORD *size)
{
    *size=0;
    if(!pool_alive(c) || !shared_connected(pipe) || wcsnlen(cwd,NS_BASE)>=NS_BASE) return 125;
    HANDLE r,w;
    if(!CreatePipe(&r,&w,NULL,8192)) return 125;
    DWORD result=125;
    BOOL ok=bind_query(c,op,cwd,w);
    CloseHandle(w);
    if(!ok || !shared_connected(pipe) || !ns_resume(c,(int)c->pi.dwProcessId)) goto done;
    ULONGLONG start=GetTickCount64();
    for(;;){
        DWORD status=WaitForSingleObject(ns_process(c),25);
        if(status==WAIT_OBJECT_0) break;
        if(status!=WAIT_TIMEOUT) goto done;
        if(!shared_connected(pipe)){result=130;goto done;}
        DWORD handles;
        if(!GetProcessHandleCount(ns_process(c),&handles) || handles>96) goto done;
        if(GetTickCount64()-start>=3000){result=124;goto done;}
    }
    DWORD n=0;
    if(!GetExitCodeProcess(ns_process(c),&n) || n>255) goto done;
    DWORD count=0;
    if(!PeekNamedPipe(r,NULL,0,NULL,&count,NULL)){
        if(GetLastError()!=ERROR_BROKEN_PIPE) goto done;
        count=0;
    }
    if(count>4096 || (count && (!ReadFile(r,data,count,size,NULL) || *size!=count))){
        *size=0;
        goto done;
    }
    result=n;
done:
    CloseHandle(r);
    return result;
}
