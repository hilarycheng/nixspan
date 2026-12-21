#define NX_PROMPT_POOL
#include "win32-launch.c"

int ns_foreground(int pid){return pid>0;}

#define CHECK(x) do{ if(!(x)){fprintf(stderr,"failure at line %d, error %lu\n",__LINE__,GetLastError());ExitProcess(1);} }while(0)

enum { QUERIES=ARRAYSIZE(prompt_args), DEPTH=2 };
static const DWORD expected[]={0,0,0,0,1,0,128,0,0,0,0};
static WCHAR cwd[MAX_PATH],env[]=L"GIT_CONFIG_NOSYSTEM=1\0GIT_OPTIONAL_LOCKS=0\0GIT_TERMINAL_PROMPT=0\0HOME=/home\0NIXSPAN_PROMPT_POOL=1\0PATH=/bin\0";
static const WCHAR *envp[12];
static char output[QUERIES][2048];
static long long hz;

static long long tick(void)
{
    LARGE_INTEGER v;
    CHECK(QueryPerformanceCounter(&v));
    return v.QuadPart;
}

static double ms(long long t){return 1000.0*t/hz;}

static void arguments(size_t index,WCHAR *text,const WCHAR **v)
{
    CHECK(!wcscpy_s(text,192,prompt_args[index]));
    size_t n=0;
    v[n++]=L"nxgit";
    WCHAR *s=text;
    while(*s){
        CHECK(*s++=='"' && n<15);
        v[n++]=s;
        s=wcschr(s,'"');
        CHECK(s);
        *s++=0;
        if(*s) CHECK(*s++==' ');
    }
    v[n]=NULL;
}

static void run(int batch,int mode)
{
    WarmSlot *slots[DEPTH]={0};
    Launch *ready[DEPTH]={0};
    long long start=tick();
    if(mode==2){
        for(int i=0;i<DEPTH;i++){
            slots[i]=ns_queue_warm(L"nxgit");
            CHECK(slots[i]);
        }
        for(int i=0;i<DEPTH;i++){
            ready[i]=ns_take_warm(slots[i]);
            CHECK(ready[i]);
            slots[i]=NULL;
        }
    }
    long long begin=tick(),first=0,waiting=0,binding=0;
    int warmed=0;
    for(int i=0;i<QUERIES;i++){
        WCHAR line[256],text[192];
        const WCHAR *argv[16];
        arguments(i,text,argv);
        CHECK(swprintf_s(line,ARRAYSIZE(line),L"\"git\" %ls",prompt_args[i])>0);
        HANDLE r,w;
        CHECK(CreatePipe(&r,&w,NULL,4096));
        ULONG kind[3]={0,NS_WRITER,0};
        HANDLE handles[3]={NULL,w,NULL};
        NsFd fd[2]={{0},{NS_WRITER,w}};
        Launch *child;
        int pid=0;
        int j=i%DEPTH;
        if(!mode){
            BOOL handled=FALSE;
            child=prompt_git(L"\\git.exe",line,env,kind,handles,&pid,&handled);
            CHECK(handled);
        }else{
            if(mode==1 && i<2){
                child=prompt_start(i,env,cwd,kind,handles,&pid,FALSE);
            }else{
                long long t=tick();
                child=ready[j]?ready[j]:ns_take_warm(slots[j]);
                ready[j]=NULL;
                slots[j]=NULL;
                long long taken=tick();
                waiting+=taken-t;
                CHECK(child);
                pid=ns_bind_warm(child,argv,envp,cwd,fd,2);
                binding+=tick()-taken;
            }
            if(mode==1 && i==1){
                for(int k=0;k<DEPTH;k++){
                    slots[k]=ns_queue_warm(L"nxgit");
                    CHECK(slots[k]);
                }
            }else if((mode==2 || i>=2) && i+DEPTH<QUERIES){
                slots[j]=ns_queue_warm(L"nxgit");
                CHECK(slots[j]);
            }
        }
        CHECK(child && pid>0);
        warmed+=child->release!=NULL;
        CHECK(CloseHandle(w) && ns_resume(child,pid));
        DWORD code=ns_wait(child);
        ns_release(child);
        char buf[2048];
        DWORD n=0;
        CHECK(PeekNamedPipe(r,NULL,0,NULL,&n,NULL) || GetLastError()==ERROR_BROKEN_PIPE);
        CHECK(n<sizeof buf);
        if(n){DWORD got;CHECK(ReadFile(r,buf,n,&got,NULL) && got==n);}
        buf[n]=0;
        CloseHandle(r);
        if(code!=expected[i]) fprintf(stderr,"mode %d query %d status %lu\n",mode,i,code);
        CHECK(code==expected[i]);
        if(i==7) CHECK(!strcmp(buf,"nxbranch\n"));
        if(batch<0 && !mode) memcpy(output[i],buf,n+1);
        else CHECK(!strcmp(buf,output[i]));
        if(i==1) first=tick();
    }
    long long end=tick();
    CHECK(warmed==(mode==2?11:9));
    if(batch>=0){
        printf("%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",batch,mode,warmed,
               ms(begin-start),ms(first-begin),ms(waiting),ms(binding),ms(end-begin),ms(end-start));
        fflush(stdout);
    }
}

int main(void)
{
    LARGE_INTEGER freq;
    CHECK(SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32));
    CHECK(QueryPerformanceFrequency(&freq) && ns_session()==1 && git_prewarm && !wcscmp(git_precreate,L"2"));
    hz=freq.QuadPart;
    DWORD len=GetCurrentDirectoryW(MAX_PATH,cwd);
    CHECK(len && len<MAX_PATH && ns_valid_cwd(cwd,&session) && wcsstr(cwd,L"\\home\\case-"));
    size_t n=0;
    for(WCHAR *s=env;*s;s+=wcslen(s)+1){
        CHECK(n+1<ARRAYSIZE(envp));
        envp[n++]=s;
    }
    puts("batch,mode,warmed,seed_ms,first_pair_ms,wait_ms,bind_ms,ready_ms,total_ms");
    static const int order[][3]={{0,1,2},{2,1,0},{1,2,0},{0,2,1},{2,0,1},{1,0,2}};
    for(int i=-2;i<36;i++)
        for(int j=0;j<3;j++) run(i,i<0?j:order[i%6][j]);
    return 0;
}
