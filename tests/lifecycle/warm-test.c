#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "win32-launch.h"

#define CHECK(x) do{ if(!(x)){fprintf(stderr,"failure at line %d, error %lu\n",__LINE__,GetLastError());ExitProcess(1);} }while(0)

int ns_foreground(int pid){return pid>0;}

static WCHAR home[MAX_PATH];
static const WCHAR *empty[]={L"empty",NULL};
static const WCHAR *none[]={NULL};

static void environment_limits(void)
{
    static NsBinding b={.argc=1,.args=2,.text=L"x"};
    static WCHAR names[NS_ITEMS+1][20];
    static const WCHAR *env[NS_ITEMS+2];
    for(int i=0;i<=NS_ITEMS;i++){
        CHECK(swprintf_s(names[i],20,L"K%d=v=x",i)>0);
        env[i]=names[i];
    }
    WCHAR *block=b.text+b.args;
    env[NS_ITEMS]=NULL;
    CHECK(ns_pack_vector(block,env,&b.env,NULL,TRUE) && ns_valid_vectors(&b));
    env[NS_ITEMS-1]=L"K0=another";
    CHECK(ns_pack_vector(block,env,&b.env,NULL,TRUE) && !ns_valid_vectors(&b));
    env[NS_ITEMS-1]=L"k0=";
    CHECK(ns_pack_vector(block,env,&b.env,NULL,TRUE) && ns_valid_vectors(&b));
    env[NS_ITEMS]=names[NS_ITEMS];
    CHECK(!ns_pack_vector(block,env,&b.env,NULL,TRUE));
}

static void reject(const WCHAR *const args[],const WCHAR *const env[],const WCHAR *dir,
                   const NsFd *fds,size_t count)
{
    Launch *p=ns_prewarm(L"probe");
    CHECK(p);
    CHECK(!ns_bind_warm(p,args,env,dir,fds,count));
    CHECK(!ns_bind_warm(p,empty,none,home,NULL,0));
    ns_release(p);
}

static void exercise(Launch *p,int second)
{
    WCHAR path[MAX_PATH];
    CHECK(!wcscpy_s(path,MAX_PATH,home));
    if(second) CHECK(!wcscat_s(path,MAX_PATH,L"\\late dir"));
    const WCHAR *argv[]={L"custom name",L"",L"\u9999\u6e2f \"\\",second?L"b=2":L"a=1",
                         second?L"/home/late dir":L"/home",NULL};
    const WCHAR *envp[]={L"EMPTY=",second?L"TOKEN=b=2":L"TOKEN=a=1",NULL};
    HANDLE r[4],w[4];
    for(int i=0;i<4;i++) CHECK(CreatePipe(&r[i],&w[i],NULL,0));
    NsFd fd[NS_FDS]={{NS_READER,r[0]},{NS_WRITER,w[1]},{NS_WRITER,w[2]}};
    WCHAR marker[MAX_PATH];
    CHECK(swprintf_s(marker,MAX_PATH,L"%ls\\marker",path)>0);
    HANDLE file=CreateFileW(marker,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    CHECK(file!=INVALID_HANDLE_VALUE);
    fd[8]=(NsFd){NS_READ_FILE,file};
    fd[31]=(NsFd){NS_READER,r[3]};
    DWORD n;
    char value=second?'b':'a',out=0;
    CHECK(WriteFile(w[0],&value,1,&n,NULL) && n==1);
    CHECK(WriteFile(w[3],"x",1,&n,NULL) && n==1);
    int pid=ns_bind_warm(p,argv,envp,path,fd,NS_FDS);
    CHECK(pid>0 && !ns_bind_warm(p,argv,envp,path,fd,NS_FDS));
    CHECK(CloseHandle(file));
    CHECK(!ns_resume(p,pid+1) && ns_resume(p,pid) && !ns_resume(p,pid));
    DWORD status=ns_wait(p);
    if(status) fprintf(stderr,"probe returned %lu\n",status);
    CHECK(!status);
    ns_release(p);
    for(int i=0;i<4;i++) CloseHandle(w[i]);
    CHECK(ReadFile(r[1],&out,1,&n,NULL) && n==1 && out==value);
    CHECK(ReadFile(r[2],&out,1,&n,NULL) && n==1 && out=='x');
    for(int i=0;i<4;i++) CloseHandle(r[i]);
}

int main(void)
{
    environment_limits();
    CHECK(SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32));
    CHECK(ns_session()==1 && SetEnvironmentVariableW(L"UNRELATED",L"host"));
    DWORD n=GetModuleFileNameW(NULL,home,MAX_PATH);
    CHECK(n && n<MAX_PATH);
    WCHAR *sep=wcsrchr(home,L'\\');
    CHECK(sep);
    *sep=0;
    sep=wcsrchr(home,L'\\');
    CHECK(sep && !wcscpy_s(sep,MAX_PATH-(size_t)(sep-home),L"\\home"));
    CHECK(!ns_prewarm(L"..\\probe"));
    Launch *a=ns_prewarm(L"probe"),*b=ns_prewarm(L"probe");
    CHECK(a && b);
    exercise(b,1);
    exercise(a,0);
    Launch *p=ns_prewarm(L"probe");
    CHECK(p);
    int pid=ns_bind_warm(p,empty,none,home,NULL,0);
    CHECK(pid>0 && ns_resume(p,pid) && !ns_wait(p));
    ns_release(p);
    const WCHAR *bad[]={L"NOT_AN_ASSIGNMENT",NULL},*dupe[]={L"K=1",L"K=2",NULL};
    const WCHAR invalid[]={0xd800,0};
    const WCHAR *broken[]={invalid,NULL};
    reject(broken,none,home,NULL,0);
    reject(none,none,home,NULL,0);
    reject(empty,bad,home,NULL,0);
    reject(empty,dupe,home,NULL,0);
    reject(empty,none,L"..",NULL,0);
    reject(empty,none,L"C:\\",NULL,0);
    reject(empty,none,home,NULL,NS_FDS+1);
    WCHAR outside[MAX_PATH];
    CHECK(swprintf_s(outside,MAX_PATH,L"%ls\\..\\tmp",home)>0);
    reject(empty,none,outside,NULL,0);
    static WCHAR large[NS_VECTOR+1];
    for(int i=0;i<NS_VECTOR;i++) large[i]='z';
    const WCHAR *big[]={large,NULL};
    reject(big,none,home,NULL,0);
    HANDLE r,w;
    CHECK(CreatePipe(&r,&w,NULL,0) && SetHandleInformation(r,HANDLE_FLAG_INHERIT,HANDLE_FLAG_INHERIT));
    NsFd fd={NS_READER,r};
    reject(empty,none,home,&fd,1);
    CHECK(SetHandleInformation(r,HANDLE_FLAG_INHERIT,0));
    fd.kind=NS_READ_FILE;
    reject(empty,none,home,&fd,1);
    CloseHandle(r);
    CloseHandle(w);
    WarmSlot *slot=ns_queue_warm(L"probe");
    CHECK(slot);
    p=ns_take_warm(slot);
    CHECK(p);
    ns_release(p);
    DWORD before,after;
    CHECK(GetProcessHandleCount(GetCurrentProcess(),&before));
    for(int i=0;i<8;i++){
        slot=ns_queue_warm(L"probe");
        CHECK(slot);
        p=ns_take_warm(slot);
        CHECK(p);
        ns_release(p);
    }
    CHECK(GetProcessHandleCount(GetCurrentProcess(),&after) && before==after);
    p=ns_prewarm(L"probe");
    CHECK(p);
    Sleep(5200);
    CHECK(!ns_bind_warm(p,empty,none,home,NULL,0));
    ns_release(p);
    puts("PASS cancellation, expiry and stable handle count");
    puts("PASS generic prewarm: reverse dispatch, vectors, cwd, fd 0/1/2/8/31, single-use, rejection");
    return 0;
}
