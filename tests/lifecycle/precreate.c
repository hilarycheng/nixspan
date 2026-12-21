#include "win32-launch.c"
#include <psapi.h>
#include <process.h>

int ns_foreground(int pid){(void)pid;return 0;}

#define CHECK(x) do { if(!(x)){ \
    fprintf(stderr,"precreate line %d: %s (%lu)\n",__LINE__,#x,GetLastError()); \
    ExitProcess(125); \
} } while(0)

enum { LIMIT=64, QUERIES=11, COUNT=10*QUERIES };
static const WCHAR *const commands[QUERIES]={
    L"nxgit rev-parse --git-dir",L"nxgit config --bool bash.showDirtyState",
    L"nxgit diff --no-ext-diff --quiet --exit-code",
    L"nxgit diff --cached --no-ext-diff --quiet --exit-code",
    L"nxgit rev-parse --verify --quiet refs/stash",L"nxgit rev-list --left-right @{upstream}...HEAD",
    L"nxgit describe --tags --exact-match",L"nxgit symbolic-ref --quiet --short HEAD",
    L"nxgit config init.defaultBranch",L"nxgit rev-parse --show-prefix",L"nxgit rev-parse --show-toplevel"
};
static const DWORD expected[QUERIES]={0,0,0,0,1,0,128,0,0,0,0};
typedef struct { Launch *child; HANDLE output; int index; } Slot;
typedef struct { ULONGLONG ticks,cycles; } Cpu;
typedef struct { SIZE_T commit,ws; DWORD handles; Cpu cpu; } Usage;
typedef struct { DWORD size; char bytes[4096]; } Result;
static Result reference[QUERIES];
static LaunchUser owner;
static WCHAR target[MAX_PATH];
static BOOL git;
static int depth;
static Slot slots[LIMIT];
static HANDLE ready,space;
static double scale,refills[COUNT],latency[COUNT],blocked[COUNT];
static int misses;

static LONGLONG stamp(void)
{
    LARGE_INTEGER n;
    CHECK(QueryPerformanceCounter(&n));
    return n.QuadPart;
}

static ULONGLONG units(FILETIME t)
{
    return ((ULONGLONG)t.dwHighDateTime<<32)|t.dwLowDateTime;
}

static Cpu cpu(HANDLE proc)
{
    FILETIME start,end,k,u;
    Cpu v={0};
    CHECK(GetProcessTimes(proc,&start,&end,&k,&u) && QueryProcessCycleTime(proc,&v.cycles));
    v.ticks=units(k)+units(u);
    return v;
}

static void add_cpu(Cpu *sum,Cpu v)
{
    sum->ticks+=v.ticks;
    sum->cycles+=v.cycles;
}

static void measure(Usage *sum,HANDLE proc)
{
    PROCESS_MEMORY_COUNTERS_EX info={0};
    DWORD handles;
    CHECK(GetProcessMemoryInfo(proc,(PROCESS_MEMORY_COUNTERS *)&info,sizeof info));
    CHECK(GetProcessHandleCount(proc,&handles));
    sum->commit+=info.PrivateUsage;
    sum->ws+=info.WorkingSetSize;
    sum->handles+=handles;
    add_cpu(&sum->cpu,cpu(proc));
}

static void verify(Launch *child)
{
    BOOL inside=FALSE;
    CHECK(child && child->joined && owned_image(&child->pi,target) &&
          ordinary_user(&owner,child->pi.hProcess,FALSE) &&
          IsProcessInJob(child->pi.hProcess,child->job,&inside) && inside &&
          WaitForSingleObject(child->pi.hProcess,0)==WAIT_TIMEOUT);
}

static Slot create_slot(int index)
{
    WCHAR env[]=L"GIT_CONFIG_NOSYSTEM=1\0GIT_OPTIONAL_LOCKS=0\0GIT_TERMINAL_PROMPT=0\0"
                L"HOME=/home\0LC_ALL=C.UTF-8\0PATH=/bin\0";
    Slot slot={.index=index};
    HANDLE writer;
    CHECK(CreatePipe(&slot.output,&writer,NULL,4096));
    ULONG kinds[]={NS_CLOSED,NS_WRITER,NS_WRITER};
    HANDLE endpoints[]={NULL,writer,writer};
    int pid=0;
    slot.child=ns_prepare(git?L"nxgit":L"nxempty",git?commands[index%QUERIES]:L"nxempty",
                          env,kinds,endpoints,&pid);
    CHECK(CloseHandle(writer));
    verify(slot.child);
    CHECK(pid>0 && (DWORD)pid==slot.child->pi.dwProcessId);
    return slot;
}

static Cpu execute(Slot slot,int index,BOOL warm)
{
    Launch *child=slot.child;
    CHECK(index==slot.index);
    verify(child);
    CHECK(ns_resume(child,(int)child->pi.dwProcessId));
    CHECK(WaitForSingleObject(child->pi.hProcess,30000)==WAIT_OBJECT_0);
    DWORD code=ns_wait(child);
    Cpu used=cpu(child->pi.hProcess);
    Result actual={0};
    for(;;){
        DWORD got=0;
        CHECK(actual.size<sizeof actual.bytes);
        if(!ReadFile(slot.output,actual.bytes+actual.size,(DWORD)sizeof actual.bytes-actual.size,&got,NULL)){
            CHECK(GetLastError()==ERROR_BROKEN_PIPE);
            break;
        }
        if(!got) break;
        actual.size+=got;
    }
    CHECK(CloseHandle(slot.output));
    ns_release(child);
    int query=index%QUERIES;
    if(code!=(git?expected[query]:0)){
        fprintf(stderr,"command %d returned %lu, %lu output bytes\n",query,code,actual.size);
        ExitProcess(124);
    }
    if(warm) reference[query]=actual;
    else CHECK(actual.size==reference[query].size &&
               !memcmp(actual.bytes,reference[query].bytes,actual.size));
    return used;
}

static unsigned __stdcall supply(void *arg)
{
    (void)arg;
    for(int i=0;i<COUNT;i++){
        CHECK(WaitForSingleObject(space,30000)==WAIT_OBJECT_0);
        LONGLONG start=stamp();
        slots[i%depth]=create_slot(i+depth);
        refills[i]=(stamp()-start)*scale;
        CHECK(ReleaseSemaphore(ready,1,NULL));
    }
    return 0;
}

static Slot take(int i)
{
    if(!depth) return create_slot(i);
    LONGLONG start=stamp();
    DWORD status=WaitForSingleObject(ready,0);
    if(status==WAIT_TIMEOUT){
        misses++;
        CHECK(WaitForSingleObject(ready,30000)==WAIT_OBJECT_0);
        blocked[i]=(stamp()-start)*scale;
    }else CHECK(status==WAIT_OBJECT_0);
    Slot slot=slots[i%depth];
    CHECK(ReleaseSemaphore(space,1,NULL));
    return slot;
}

static void list(const char *name,const double *data)
{
    printf(",\"%s\":[",name);
    for(int i=0;i<COUNT;i++) printf("%s%.5f",i?",":"",data[i]);
    putchar(']');
}

static void report_cpu(const char *name,Cpu a,Cpu b)
{
    CHECK(b.ticks>=a.ticks && b.cycles>=a.cycles);
    printf(",\"%s_ms\":%.4f,\"%s_cycles\":%llu",name,(b.ticks-a.ticks)/10000.0,name,b.cycles-a.cycles);
}

static void benchmark(void)
{
    HANDLE self=GetCurrentProcess(),worker=NULL;
    Usage before={0},parent={0},children={0},after={0};
    Cpu idle0={0},idle1={0},executed={0};
    measure(&before,self);
    LONGLONG t0=stamp();
    if(depth){
        ready=CreateSemaphoreW(NULL,depth,depth,NULL);
        space=CreateSemaphoreW(NULL,0,depth,NULL);
        CHECK(ready && space);
        for(int i=0;i<depth;i++) slots[i]=create_slot(i);
        worker=(HANDLE)_beginthreadex(NULL,0,supply,NULL,0,NULL);
        CHECK(worker);
    }
    double fill=(stamp()-t0)*scale;
    Cpu filled=cpu(self);
    Sleep(100);
    for(int i=0;i<depth;i++){
        verify(slots[i].child);
        measure(&children,ns_process(slots[i].child));
    }
    measure(&parent,self);
    Cpu idle_parent=cpu(self);
    idle0=children.cpu;
    LONGLONG idle_start=stamp();
    Sleep(1000);
    double idle_ms=(stamp()-idle_start)*scale;
    Cpu idle_end=cpu(self);
    for(int i=0;i<depth;i++) add_cpu(&idle1,cpu(ns_process(slots[i].child)));
    Cpu begin=cpu(self);
    LONGLONG launch=stamp();
    for(int i=0;i<COUNT;i++){
        LONGLONG start=stamp();
        Slot slot=take(i);
        add_cpu(&executed,execute(slot,i,FALSE));
        latency[i]=(stamp()-start)*scale;
    }
    double active=(stamp()-launch)*scale;
    if(depth){
        DWORD status;
        CHECK(WaitForSingleObject(worker,30000)==WAIT_OBJECT_0 &&
              GetExitCodeThread(worker,&status) && !status);
    }
    double restored=(stamp()-launch)*scale;
    Cpu end=cpu(self);
    LONGLONG drain_start=stamp();
    if(depth){
        for(int i=COUNT;i<COUNT+depth;i++){
            CHECK(WaitForSingleObject(ready,0)==WAIT_OBJECT_0);
            execute(slots[i%depth],i,FALSE);
        }
        CHECK(CloseHandle(worker) && CloseHandle(space) && CloseHandle(ready));
    }
    double drain=(stamp()-drain_start)*scale;
    measure(&after,self);
    CHECK(after.handles==before.handles);
    printf("{\"work\":\"%s\",\"depth\":%d,\"rid\":%lu,\"count\":%d,\"misses\":%d",
           git?"git":"empty",depth,owner.level,COUNT,misses);
    printf(",\"fill_ms\":%.5f,\"idle_ms\":%.5f,\"active_ms\":%.5f,\"restored_ms\":%.5f,\"drain_ms\":%.5f",
           fill,idle_ms,active,restored,drain);
    printf(",\"child_commit\":%zu,\"child_ws\":%zu,\"child_handles\":%lu",
           children.commit,children.ws,children.handles);
    printf(",\"parent_commit_delta\":%lld,\"parent_ws_delta\":%lld,\"parent_handles_delta\":%ld",
           (long long)parent.commit-(long long)before.commit,(long long)parent.ws-(long long)before.ws,
           (long)parent.handles-(long)before.handles);
    printf(",\"handles_before\":%lu,\"handles_after\":%lu",before.handles,after.handles);
    report_cpu("fill_parent",before.cpu,filled);
    report_cpu("idle_parent",idle_parent,idle_end);
    report_cpu("idle_children",idle0,idle1);
    report_cpu("active_parent",begin,end);
    report_cpu("active_children",(Cpu){0},executed);
    list("latency_ms",latency);
    if(depth){
        list("blocked_ms",blocked);
        list("refill_ms",refills);
    }
    puts("}");
}

int main(int argc,char **argv)
{
    CHECK(argc==3 && (!strcmp(argv[1],"git") || !strcmp(argv[1],"empty")));
    git=!strcmp(argv[1],"git");
    const char *sizes[]={"0","1","4","16","64"};
    size_t i=0;
    while(i<ARRAYSIZE(sizes) && strcmp(sizes[i],argv[2])) i++;
    CHECK(i<ARRAYSIZE(sizes));
    depth=atoi(sizes[i]);
    LARGE_INTEGER frequency;
    CHECK(SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) &&
          ordinary_user(&owner,GetCurrentProcess(),TRUE) && QueryPerformanceFrequency(&frequency));
    scale=1000.0/(double)frequency.QuadPart;
    WCHAR dir[MAX_PATH],cwd[MAX_PATH];
    DWORD len=GetModuleFileNameW(NULL,dir,ARRAYSIZE(dir));
    CHECK(len && len<ARRAYSIZE(dir));
    WCHAR *leaf=wcsrchr(dir,L'\\');
    CHECK(leaf);
    *leaf=0;
    HANDLE bin=lock_path(dir,TRUE);
    CHECK(bin && swprintf_s(target,ARRAYSIZE(target),L"%ls\\%ls.exe",dir,git?L"nxgit":L"nxempty")>0);
    HANDLE image=lock_path(target,FALSE);
    CHECK(image && compatible_image(image,IMAGE_SUBSYSTEM_NATIVE,FALSE));
    leaf=wcsrchr(dir,L'\\');
    CHECK(leaf && !_wcsicmp(leaf,L"\\bin"));
    *leaf=0;
    len=GetCurrentDirectoryW(ARRAYSIZE(cwd),cwd);
    CHECK(len && len<ARRAYSIZE(cwd) && !_wcsnicmp(cwd,dir,wcslen(dir)) &&
          !_wcsnicmp(cwd+wcslen(dir),L"\\case-",6));
    leaf=wcsrchr(cwd,L'\\');
    CHECK(leaf && !_wcsicmp(leaf,L"\\repo") && wcschr(cwd+wcslen(dir)+1,L'\\')==leaf);
    HANDLE repo=lock_path(cwd,TRUE);
    CHECK(repo && ns_session()==1);
    for(int j=0;j<QUERIES;j++) execute(create_slot(j),j,TRUE);
    benchmark();
    CHECK(CloseHandle(repo) && CloseHandle(image) && CloseHandle(bin));
    return 0;
}
