#include "pool-clock.h"
#include "win32-launch.c"
#include "core/worker-pool.c"
#include "core/session-daemon.c"

#define CHECK(x) do{if(!(x)){fprintf(stderr,"failure at %d: %s (%lu)\n",__LINE__,#x,GetLastError());ExitProcess(1);}}while(0)

int ns_foreground(int pid){return pid>0;}

enum { WARMUP_RUNS=20, COUNT=198 };

typedef struct {
    RunClock run;
    ChildClock child;
    long long begin,end;
    int source;
} Sample;

static Sample rows[3][COUNT];
static WCHAR cwd[MAX_PATH];
static const WCHAR *yes[]={L"true",NULL},*date[]={L"date",L"-u",L"+%s",NULL},*env[]={L"TZ=UTC0",NULL};

static void output(const char *mode,int paced,const Sample *samples)
{
    LARGE_INTEGER hz;
    CHECK(QueryPerformanceFrequency(&hz));
    for(int i=0;i<COUNT;i++){
        const Sample *s=&samples[i];
        const RunClock *r=&s->run;
        const BirthClock *b=&r->born;
        const ChildClock *c=&s->child;
        printf("%s,%d,%s,%d,%d,%lld",mode,paced,((i/2)%2 ^ (i==COUNT-1))?"date":"true",i,s->source,hz.QuadPart);
        long long fields[]={s->begin,s->end,r->wait,r->bind,r->dispatch,r->exited,r->closed,
            r->ipc[START],r->ipc[READY],r->ipc[CLAIM],r->ipc[CONSUME],
            b->queued,b->start,b->image,b->token,b->create,b->created,b->resume,b->ready,
            c->entry,c->ready,c->wake,c->bound,c->env,c->args,c->end,c->returned,c->leaving,r->primary,
            r->startup.kernel,r->startup.user,r->final.kernel,r->final.user};
        for(size_t j=0;j<ARRAYSIZE(fields);j++) printf(",%lld",fields[j]);
        putchar('\n');
    }
}

static Launch *collect_generic(WarmSlot *slot)
{
    CHECK(slot && WaitForSingleObject(slot->worker,3500)==WAIT_OBJECT_0);
    Launch *child=ns_take_warm(slot);
    CHECK(child);
    return child;
}

static void measure(const char *mode,int pooled,int paced)
{
    NxPool *pool=NULL;
    Launch *ready[2]={0};
    WarmSlot *next[2]={0};
    long long queued[2]={0};
    if(pooled){
        NsMounts table={.count=1};
        CHECK(!wcscpy_s(table.entry[0].key,NS_POINT,L"/home"));
        CHECK(!wcscpy_s(table.entry[0].base,NS_BASE,cwd));
        pool=pooled==2?nx_pool_open_parallel(&table,2):nx_pool_open(&table,2);
        CHECK(pool && nx_pool_fill(pool));
    }else for(int i=0;i<2;i++){
        ready[i]=ns_prewarm(L"command");
        CHECK(ready[i]);
    }

    const char *methods[]={"normal","direct","cexit"};
    int variants=!strcmp(mode,"exit")?3:1;
    for(int i=0;i<(WARMUP_RUNS+COUNT)*variants;i++){
        if(paced) Sleep(60);
        int step=i%(WARMUP_RUNS*variants);
        if(i>=WARMUP_RUNS*variants) step=i-WARMUP_RUNS*variants;
        int sample=step/variants;
        exit_mode=(DWORD)((sample+step%variants)%variants);
        int index=i%2,stamp=(sample/2)%2 ^ (sample==COUNT-1);
        const WCHAR *const *args=stamp?date:yes;
        HANDLE r=NULL,w=NULL;
        NxSource source=NX_HIT;
        active=(RunClock){0};
        Sample s={0};
        s.begin=life_now();
        if(stamp) CHECK(CreatePipe(&r,&w,NULL,0));
        NsFd fd[2]={{0},{NS_WRITER,w}};
        if(pooled){
            CHECK(nx_pool_run(pool,stamp?NX_DATE:NX_TRUE,args,env,cwd,stamp?fd:NULL,stamp?2:0,
                              NULL,2000,&source)==0);
        }else{
            Launch *child=ready[index];
            if(!child){
                WarmSlot *slot=next[index];
                long long before=life_now();
                DWORD status=WaitForSingleObject(slot->worker,0);
                if(status==WAIT_TIMEOUT){
                    source=NX_REFILL;
                    CHECK(WaitForSingleObject(slot->worker,3500)==WAIT_OBJECT_0);
                }else CHECK(status==WAIT_OBJECT_0);
                active.wait=life_now()-before;
                child=ns_take_warm(slot);
                CHECK(child);
            }
            ready[index]=NULL;
            const long long *t=child->life;
            active.born=(BirthClock){queued[index],t[0],t[2],t[2],t[5],t[6],t[8],child->warm_ready};
            long long binding=life_now();
            int pid=ns_bind_warm(child,args,env,cwd,stamp?fd:NULL,stamp?2:0);
            active.bind=life_now()-binding;
            active.startup=cpu_clock(ns_process(child));
            active.dispatch=life_now();
            CHECK(pid && ns_resume(child,pid));
            CHECK(WaitForSingleObject(child->pi.hThread,2000)==WAIT_OBJECT_0);
            active.primary=life_now();
            CHECK(WaitForSingleObject(ns_process(child),2000)==WAIT_OBJECT_0);
            CHECK(!ns_wait(child));
            active.exited=life_now();
            active.final=cpu_clock(ns_process(child));
            ns_release(child);
            queued[index]=life_now();
            active.closed=queued[index]-active.exited;
            next[index]=ns_queue_warm(L"command");
            CHECK(next[index]);
        }
        if(stamp){
            DWORD got;
            char buf[12]={0};
            CloseHandle(w);
            CHECK(ReadFile(r,buf,11,&got,NULL) && got==11 && buf[10]=='\n' && atol(buf)>1600000000);
            CHECK(ReadFile(r,&s.child,sizeof s.child,&got,NULL) && got==sizeof s.child);
            CloseHandle(r);
        }
        s.end=life_now();
        s.source=(int)source;
        s.run=active;
        if(i>=WARMUP_RUNS*variants) rows[exit_mode][sample]=s;
    }

    if(pooled){
        CHECK(nx_pool_fill(pool));
        nx_pool_close(pool);
    }else for(int i=0;i<2;i++) ns_release(collect_generic(next[i]));
    for(int j=0;j<variants;j++) output(variants==1?mode:methods[j],paced,rows[j]);
}

int main(int argc,char **argv)
{
    LaunchUser user={0};
    CHECK(argc==2 && SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32));
    CHECK(ordinary_user(&user,GetCurrentProcess(),TRUE));
    DWORD n=GetCurrentDirectoryW(MAX_PATH,cwd);
    CHECK(n && n<MAX_PATH);
    int exits=!strcmp(argv[1],"exit");
    int pooled=!strcmp(argv[1],"parallel")?2:(exits || !strcmp(argv[1],"p2"));
    serialize_generic=!strcmp(argv[1],"serial");
    CHECK(pooled || ((serialize_generic || !strcmp(argv[1],"generic")) && ns_session()==1));
    if(!exits) measure(argv[1],pooled,0);
    if(!serialize_generic) measure(argv[1],pooled,1);
    return 0;
}
