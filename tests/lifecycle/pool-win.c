#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include "win32-launch.h"
#include "core/worker-pool.c"
#include "core/session-daemon.c"

#define CHECK(x) do{if(!(x)){fprintf(stderr,"failure at %d: %s (%lu)\n",__LINE__,#x,GetLastError());ExitProcess(1);}}while(0)

int ns_foreground(int pid){return pid>0;}
HANDLE ns_process(const Launch *);
static WCHAR home[MAX_PATH];
static NsMounts table;
static const WCHAR *yes[]={L"true",NULL},*date[]={L"date",L"-u",L"+%s",NULL},*env[]={L"TZ=UTC0",NULL};
static long long hz;

static long long tick(void)
{
    LARGE_INTEGER value;
    CHECK(QueryPerformanceCounter(&value));
    return value.QuadPart;
}

static long long elapsed(long long start)
{
    return (tick()-start)*1000000000/hz;
}

static void memory(const char *name,const char *role,HANDLE process)
{
    PROCESS_MEMORY_COUNTERS_EX info={0};
    DWORD count;
    CHECK(GetProcessMemoryInfo(process,(PROCESS_MEMORY_COUNTERS *)&info,sizeof info));
    CHECK(GetProcessHandleCount(process,&count));
    printf("memory,%s,%s,%zu,%zu,%lu\n",name,role,info.WorkingSetSize/1024,info.PrivateUsage/1024,count);
}

static void denied(HANDLE token,HANDLE object)
{
    SECURITY_INFORMATION fields=OWNER_SECURITY_INFORMATION|GROUP_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION;
    DWORD size,granted;
    union { SECURITY_DESCRIPTOR sd; BYTE storage[4096]; } security;
    CHECK(GetKernelObjectSecurity(object,fields,&security.sd,sizeof security,&size));
    GENERIC_MAPPING map={READ_CONTROL|PROCESS_VM_READ,WRITE_DAC|PROCESS_VM_WRITE,SYNCHRONIZE,PROCESS_ALL_ACCESS};
    PRIVILEGE_SET privileges;
    BOOL allowed;
    size=sizeof privileges;
    CHECK(AccessCheck(&security.sd,token,MAXIMUM_ALLOWED,&map,&privileges,&size,&granted,&allowed));
    CHECK(!allowed || !(granted & (PROCESS_VM_READ|PROCESS_VM_WRITE|PROCESS_VM_OPERATION|PROCESS_DUP_HANDLE|
          PROCESS_CREATE_THREAD|PROCESS_TERMINATE|PROCESS_SUSPEND_RESUME|PROCESS_CREATE_PROCESS|WRITE_DAC|WRITE_OWNER)));
}

static void check_pool(void)
{
    NxPool *p=nx_pool_open(&table,2);
    CHECK(p && nx_pool_fill(p));
    Worker *a=p->slots[0].worker,*b=p->slots[1].worker;
    HANDLE token,copy;
    CHECK(a && b && in_job(a) && in_job(b));
    CHECK(OpenProcessToken(a->process,TOKEN_QUERY|TOKEN_DUPLICATE,&token) && denied_user(token));
    CHECK(DuplicateToken(token,SecurityIdentification,&copy));
    denied(copy,GetCurrentProcess());
    denied(copy,p->daemon->process);
    denied(copy,b->process);
    CloseHandle(copy);
    CloseHandle(token);
    NxSource kind;
    const WCHAR *bad[]={L"date",L"--set",L"now",NULL};
    CHECK(nx_pool_run(p,NX_DATE,bad,env,home,NULL,0,NULL,2000,&kind)==125);
    CHECK(nx_pool_run(p,NX_TRUE,date,env,home,NULL,0,NULL,2000,&kind)==125);
    CHECK(nx_pool_run(p,NX_LS,yes,env,home,NULL,0,NULL,2000,&kind)==125);
    CHECK(nx_pool_run(p,NX_TRUE,yes,env,L"..",NULL,0,NULL,2000,&kind)==125);
    HANDLE cancel=CreateEventW(NULL,TRUE,TRUE,NULL);
    CHECK(cancel && nx_pool_run(p,NX_TRUE,yes,env,home,NULL,0,cancel,2000,&kind)==130);
    CHECK(finish(a,cancel,1000)==130 && WaitForSingleObject(a->process,1000)==WAIT_OBJECT_0);
    CloseHandle(cancel);
    CHECK(in_job(b));
    CHECK(nx_pool_run(p,NX_TRUE,yes,env,home,NULL,0,NULL,2000,&kind)==0 && kind==NX_HIT);
    CHECK(nx_pool_fill(p));
    nx_pool_close(p);
    p=nx_pool_open(&table,1);
    CHECK(p && !nx_pool_run(p,NX_TRUE,yes,env,home,NULL,0,NULL,2000,&kind) && kind==NX_COLD);
    CHECK(nx_pool_fill(p));
    nx_pool_close(p);
    puts("PASS restricted access, cancellation, sibling isolation and refill");
}

static void stall(void)
{
    NxPool *p=nx_pool_open(&table,2);
    CHECK(p && nx_pool_fill(p));
    HANDLE self=GetCurrentProcess(),first=NULL;
    CHECK(DuplicateHandle(self,p->slots[0].worker->process,self,&first,SYNCHRONIZE,FALSE,0));
    NxSource kind;
    long long start=tick();
    CHECK(nx_pool_run(p,NX_TRUE,yes,env,home,NULL,0,NULL,75,&kind)==124);
    CHECK(WaitForSingleObject(first,1000)==WAIT_OBJECT_0 && in_job(p->slots[1].worker));
    CHECK(elapsed(start)<2000000000);
    CloseHandle(first);
    printf("PASS stuck worker cleanup in %lld ms, sibling alive\n",elapsed(start)/1000000);
    nx_pool_close(p);
}

static void bench(int pooled,int spaced)
{
    const char *mode=pooled?(spaced?"p2-paced":"p2"):(spaced?"generic-paced":"generic");
    NxPool *p=NULL;
    Launch *ready[2]={0};
    WarmSlot *next[2]={0};
    long long start=tick();
    if(pooled){
        p=nx_pool_open(&table,2);
        CHECK(p && nx_pool_fill(p));
    }else{
        for(int i=0;i<2;i++){
            ready[i]=ns_prewarm(L"command");
            CHECK(ready[i]);
        }
    }
    printf("setup,%s,%lld\n",mode,elapsed(start));
    memory(mode,"parent",GetCurrentProcess());
    if(pooled) memory(mode,"daemon",p->daemon->process);
    for(int i=0;i<2;i++) memory(mode,"worker",pooled?p->slots[i].worker->process:ns_process(ready[i]));
    for(int i=0;i<84;i++){
        if(spaced) Sleep(60);
        int index=i%2,stamp=(i/2)%2;
        const WCHAR *const *args=stamp?date:yes;
        HANDLE r=NULL,w=NULL;
        start=tick();
        if(stamp) CHECK(CreatePipe(&r,&w,NULL,0));
        NsFd fd[2]={{0},{NS_WRITER,w}};
        NxSource source=NX_HIT;
        if(pooled){
            CHECK(nx_pool_run(p,stamp?NX_DATE:NX_TRUE,args,env,home,stamp?fd:NULL,stamp?2:0,
                              NULL,2000,&source)==0);
        }else{
            Launch *child=ready[index];
            if(!child) child=ns_take_warm(next[index]);
            CHECK(child);
            ready[index]=NULL;
            int pid=ns_bind_warm(child,args,env,home,stamp?fd:NULL,stamp?2:0);
            CHECK(pid && ns_resume(child,pid) && !ns_wait(child));
            ns_release(child);
            next[index]=ns_queue_warm(L"command");
            CHECK(next[index]);
        }
        if(stamp){
            DWORD size;
            char buf[32]={0};
            CloseHandle(w);
            CHECK(ReadFile(r,buf,sizeof buf-1,&size,NULL) && size==11 && buf[10]=='\n' && atol(buf)>1600000000);
            CloseHandle(r);
        }
        long long ns=elapsed(start);
        if(i>=4) printf("time,%s,%s,%d,%lld,0\n",mode,stamp?"date":"true",pooled?(int)source:0,ns);
    }
    if(pooled){
        CHECK(nx_pool_fill(p));
        nx_pool_close(p);
    }else for(int i=0;i<2;i++){
        Launch *child=ns_take_warm(next[i]);
        CHECK(child);
        ns_release(child);
    }
}

int main(int argc,char **argv)
{
    LaunchUser user={0};
    LARGE_INTEGER freq;
    CHECK(argc==2 && SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32));
    CHECK(ordinary_user(&user,GetCurrentProcess(),TRUE));
    CHECK(QueryPerformanceFrequency(&freq));
    hz=freq.QuadPart;
    DWORD n=GetCurrentDirectoryW(MAX_PATH,home);
    CHECK(n && n<MAX_PATH);
    table.count=1;
    CHECK(!wcscpy_s(table.entry[0].base,NS_BASE,home));
    CHECK(!wcscpy_s(table.entry[0].key,NS_POINT,L"/home"));
    int pooled=!strcmp(argv[1],"p2");
    if(!strcmp(argv[1],"stall")){stall();return 0;}
    if(!strcmp(argv[1],"check")){check_pool();return 0;}
    CHECK(pooled || (!strcmp(argv[1],"generic") && ns_session()==1));
    bench(pooled,0);
    bench(pooled,1);
    return 0;
}
