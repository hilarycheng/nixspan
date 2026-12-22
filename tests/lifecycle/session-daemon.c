#include <stdio.h>
#include "core/session-daemon.c"

#define CHECK(x) do{ if(!(x)){fprintf(stderr,"failure at %d: %s, error %lu\n",__LINE__,#x,GetLastError());ExitProcess(1);} }while(0)

static int fake_peer(void)
{
    Frame frame;
    DWORD size;
    for(int i=0;i<2;i++){
        if(!ReadFile(GetStdHandle(STD_INPUT_HANDLE),&frame,sizeof frame,&size,NULL) || size!=sizeof frame) return 2;
        frame.status=NX_GRANTED;
        if(i){
            if(frame.command==NX_DATE){Sleep(6000);return 2;}
            if(frame.command==NX_LS) frame.sequence--;
            frame.id=1;
        }
        if(!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),&frame,sizeof frame,&size,NULL) || size!=sizeof frame) return 2;
    }
    Sleep(6000);
    return 2;
}

static HANDLE watch(NxDaemon *s)
{
    BOOL joined=FALSE;
    HANDLE h=NULL,self=GetCurrentProcess();
    CHECK(s && s->process && GetProcessId(s->process)!=GetCurrentProcessId());
    CHECK(IsProcessInJob(s->process,s->job,&joined) && joined);
    CHECK(DuplicateHandle(self,s->process,self,&h,SYNCHRONIZE,FALSE,0));
    return h;
}

static void closed(NxDaemon *s,HANDLE h)
{
    nx_daemon_close(s);
    CHECK(WaitForSingleObject(h,3000)==WAIT_OBJECT_0);
    CloseHandle(h);
}

static void faults(void)
{
    NxCommand cases[]={NX_TRUE,NX_LS,NX_DATE};
    for(size_t i=0;i<ARRAYSIZE(cases);i++){
        NxDaemon *s=nx_daemon_open();
        HANDLE h=watch(s);
        NxTicket ticket={0};
        ULONGLONG start=GetTickCount64();
        CHECK(nx_claim(s,cases[i],&ticket)==NX_CLOSED && !ticket.id);
        ULONGLONG elapsed=GetTickCount64()-start;
        CHECK(elapsed<REQUEST_MS+1500);
        if(cases[i]==NX_DATE){
            CHECK(elapsed+50>=REQUEST_MS);
            printf("timeout %llu ms\n",elapsed);
        }
        CHECK(nx_claim(s,NX_TRUE,&ticket)==NX_CLOSED);
        closed(s,h);
    }
    puts("PASS forged grant, stale reply, stalled daemon and job cleanup");
}

static void check_rights(NxDaemon *s)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
    DWORD limits=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    CHECK(QueryInformationJobObject(s->job,JobObjectExtendedLimitInformation,&info,sizeof info,NULL));
    CHECK((info.BasicLimitInformation.LimitFlags&limits)==limits);
    CHECK(info.BasicLimitInformation.ActiveProcessLimit==1 && info.ProcessMemoryLimit==16*1024*1024);
    SECURITY_INFORMATION fields=OWNER_SECURITY_INFORMATION|GROUP_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION;
    DWORD size,granted;
    union { SECURITY_DESCRIPTOR sd; BYTE storage[1024]; } security;
    CHECK(GetKernelObjectSecurity(s->process,fields,&security.sd,sizeof security,&size));
    HANDLE token,copy;
    CHECK(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY|TOKEN_DUPLICATE,&token));
    CHECK(DuplicateToken(token,SecurityIdentification,&copy));
    GENERIC_MAPPING map={READ_CONTROL,WRITE_DAC,SYNCHRONIZE,PROCESS_ALL_ACCESS};
    PRIVILEGE_SET privileges;
    BOOL allowed;
    size=sizeof privileges;
    CHECK(AccessCheck(&security.sd,copy,MAXIMUM_ALLOWED,&map,&privileges,&size,&granted,&allowed));
    CHECK(allowed && granted==READ_CONTROL);
    CloseHandle(copy);
    CloseHandle(token);
}

static void sessions(void)
{
    NxDaemon *a=nx_daemon_open();
    HANDLE ha=watch(a);
    check_rights(a);
    NxDaemon *b=nx_daemon_open();
    HANDLE hb=watch(b);
    CHECK(GetProcessId(a->process)!=GetProcessId(b->process));
    NxTicket x,y,z;
    CHECK(nx_reserve(a,NX_DATE,1,1,&x)==NX_GRANTED);
    CHECK(nx_reserve(b,NX_DATE,1,1,&y)==NX_GRANTED && x.id==y.id);
    CHECK(nx_ready(b,&x)==NX_DENIED && nx_ready(a,&y)==NX_DENIED);
    CHECK(nx_reserve(a,NX_TRUE,1,1,&z)==NX_BUSY);
    CHECK(nx_ready(a,&x)==NX_GRANTED && nx_ready(a,&x)==NX_DENIED);
    CHECK(nx_reserve(a,NX_TRUE,MAX_KIB,1,&z)==NX_BUSY);
    CHECK(nx_reserve(a,NX_TRUE,1,MAX_HANDLES,&z)==NX_BUSY);
    CHECK(nx_reserve(a,NX_DATE,MAX_KIB-1,MAX_HANDLES-1,&z)==NX_GRANTED);
    CHECK(nx_ready(a,&z)==NX_GRANTED && nx_claim(a,NX_TRUE,&z)==NX_MISS);
    NxTicket got;
    CHECK(nx_claim(a,NX_DATE,&got)==NX_GRANTED && got.id==x.id);
    CHECK(nx_consume(a,&z)==NX_DENIED && nx_consume(a,&got)==NX_GRANTED);
    CHECK(nx_consume(a,&got)==NX_DENIED && nx_retire(a,&z)==NX_GRANTED);
    CHECK(nx_reserve(a,(NxCommand)42,1,1,&z)==NX_DENIED);
    CHECK(nx_reserve(a,NX_DATE,UINT32_MAX,1,&z)==NX_DENIED);
    CHECK(nx_retire(b,&y)==NX_GRANTED);
    CHECK(nx_reserve(a,NX_LS,1,1,&z)==NX_GRANTED && nx_ready(a,&z)==NX_GRANTED);
    for(size_t i=0;i<MAX_SLOTS;i++) if(a->slots[i].state) a->slots[i].created-=LEASE_MS;
    CHECK(nx_claim(a,NX_LS,&got)==NX_DENIED && nx_retire(a,&z)==NX_GRANTED);
    DWORD before,after;
    CHECK(GetProcessHandleCount(a->process,&before));
    for(int i=0;i<32;i++){
        CHECK(nx_reserve(a,NX_TRUE,1,1,&x)==NX_GRANTED && nx_ready(a,&x)==NX_GRANTED);
        CHECK(nx_claim(a,NX_TRUE,&got)==NX_GRANTED && nx_consume(a,&got)==NX_GRANTED);
    }
    CHECK(GetProcessHandleCount(a->process,&after) && before==after);
    printf("daemon handles %lu -> %lu\n",before,after);
    a->buffer=(Frame){.magic=0x4453584e,.version=1,.sequence=a->sequence,.op=CLAIM,.command=NX_DATE};
    memcpy(a->buffer.session,a->session,sizeof a->session);
    CHECK(transfer(a,TRUE,GetTickCount64()+REQUEST_MS));
    CHECK(WaitForSingleObject(ha,2000)==WAIT_OBJECT_0);
    DWORD exit_code;
    CHECK(GetExitCodeProcess(a->process,&exit_code) && exit_code==1);
    CHECK(nx_claim(a,NX_DATE,&got)==NX_CLOSED);
    closed(a,ha);
    CHECK(nx_reserve(b,NX_LS,MAX_KIB,MAX_HANDLES,&x)==NX_GRANTED);
    CHECK(nx_ready(b,&x)==NX_GRANTED && nx_claim(b,NX_LS,&got)==NX_GRANTED);
    CHECK(nx_consume(b,&got)==NX_GRANTED);
    closed(b,hb);
    puts("PASS session isolation, admission, limits, expiry, replay rejection and teardown");
}

int main(int argc,char **argv)
{
    LaunchUser user={0};
    CHECK(SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32));
    CHECK(ordinary_user(&user,GetCurrentProcess(),TRUE));
    if(argc==1 && !strcmp(argv[0],"nixspand.exe")) return fake_peer();
    if(argc==2 && !strcmp(argv[1],"--faults")) faults();
    else if(argc==1) sessions();
    else return 2;
    return 0;
}
