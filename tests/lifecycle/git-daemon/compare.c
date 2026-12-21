#define NX_PROMPT_POOL
#define NX_FISH_PREWARM
#include "win32-launch.c"
#include <psapi.h>
#include "core/git-protocol.h"

int ns_foreground(int pid){return pid>0;}

#define CHECK(x) do { if(!(x)){fprintf(stderr,"check %d error %lu\n",__LINE__,GetLastError());ExitProcess(1);} } while(0)

typedef struct {
    Launch *child;
    HANDLE input,output;
    uint32_t sent;
} Session;

static WCHAR cwd[MAX_PATH],image[MAX_PATH];
static WCHAR environment[]=L"GIT_CONFIG_NOSYSTEM=1\0GIT_CONFIG_GLOBAL=/dev/null\0GIT_NO_LAZY_FETCH=1\0GIT_NO_REPLACE_OBJECTS=1\0GIT_OPTIONAL_LOCKS=0\0GIT_TERMINAL_PROMPT=0\0NIXSPAN_PROMPT_POOL=1\0PATH=/bin\0";
static double scale;
static long long tick(void)
{
    LARGE_INTEGER v;
    CHECK(QueryPerformanceCounter(&v));
    return v.QuadPart;
}

static void initialize(void)
{
    LARGE_INTEGER f;
    CHECK(SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32));
    CHECK(QueryPerformanceFrequency(&f));
    scale=1000.0/f.QuadPart;
    LaunchUser owner={0};
    CHECK(ordinary_user(&owner,GetCurrentProcess(),TRUE) && ns_session()==1);
    CHECK(session.count==4 && !wcscmp(home,L"/home"));
    CHECK(!wcscmp(git_precreate,L"2") && git_prewarm==1);
    DWORD n=GetCurrentDirectoryW(MAX_PATH,cwd);
    CHECK(n && n<MAX_PATH && ns_valid_cwd(cwd,&session));
    const WCHAR *root=session.entry[0].base;
    size_t k=wcslen(root);
    CHECK(wcsstr(root,L"\\build\\daemon-") && !wcsncmp(root,cwd,k) &&
          !wcsncmp(cwd+k,L"\\home\\case-",11));
    const WCHAR *end=wcschr(cwd+k+11,L'\\');
    CHECK(end && end>cwd+k+11 && !wcscmp(end,L"\\repo"));
    CHECK(swprintf_s(image,MAX_PATH,L"%ls\\bin\\nxgitd.exe",root)>0);
}

static HANDLE pin_directory(const WCHAR *path)
{
    UNICODE_STRING name;
    CHECK(RtlDosPathNameToNtPathName_U_WithStatus(path,&name,NULL,NULL)>=0);
    OBJECT_ATTRIBUTES attrs={0};
    attrs.Length=sizeof attrs;
    attrs.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    attrs.ObjectName=&name;
    IO_STATUS_BLOCK io;
    HANDLE h=NULL;
    NTSTATUS rc=NtOpenFile(&h,READ_CONTROL|FILE_TRAVERSE|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&attrs,&io,
                           FILE_SHARE_READ|FILE_SHARE_WRITE,FILE_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&name);
    CHECK(rc>=0);
    PSID owner=NULL;
    LaunchUser user={0};
    PSECURITY_DESCRIPTOR sd=NULL;
    CHECK(ordinary_user(&user,GetCurrentProcess(),TRUE));
    CHECK(GetSecurityInfo(h,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,&owner,NULL,NULL,NULL,&sd)==ERROR_SUCCESS);
    CHECK(owner && EqualSid(owner,user.user));
    LocalFree(sd);
    return h;
}

static Session connect_session(void)
{
    Session s={0};
    HANDLE read_end,write_end;
    CHECK(CreatePipe(&read_end,&s.input,NULL,4096));
    CHECK(CreatePipe(&s.output,&write_end,NULL,4096));
    HANDLE handles[3]={read_end,write_end,NULL};
    ULONG kinds[3]={NS_READER,NS_WRITER,0};
    int pid=0;
    s.child=prepare_native(L"nxgitd",L"\"nxgitd\"",environment,kinds,handles,&pid,FALSE,cwd,NS_LAUNCH);
    CHECK(CloseHandle(read_end) && CloseHandle(write_end));
    CHECK(s.child && warm_owned(s.child,image));
    WCHAR marker[MAX_PATH];
    CHECK(swprintf_s(marker,MAX_PATH,L"%ls\\.git",cwd)>0);
    s.child->repo=pin_directory(cwd);
    s.child->marker=pin_directory(marker);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
    CHECK(QueryInformationJobObject(s.child->job,JobObjectExtendedLimitInformation,&limits,sizeof limits,NULL));
    DWORD mask=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    CHECK((limits.BasicLimitInformation.LimitFlags&mask)==mask && limits.BasicLimitInformation.ActiveProcessLimit==1);
    HANDLE pipes[]={s.input,s.output};
    for(size_t i=0;i<ARRAYSIZE(pipes);i++){
        DWORD flags;
        CHECK(GetHandleInformation(pipes[i],&flags) && !(flags&HANDLE_FLAG_INHERIT));
    }
    CHECK(ns_resume(s.child,pid));
    return s;
}

static void disconnect(Session *s,DWORD expected)
{
    if(s->input) CHECK(CloseHandle(s->input));
    CHECK(WaitForSingleObject(s->child->pi.hProcess,5000)==WAIT_OBJECT_0);
    DWORD code=ns_wait(s->child);
    if(code!=expected) fprintf(stderr,"unexpected service exit %lu, wanted %lu\n",code,expected);
    CHECK(code==expected);
    CHECK(CloseHandle(s->output));
    ns_release(s->child);
    *s=(Session){0};
}

static void send_request(Session *s,Request q,DWORD bytes)
{
    DWORD n;
    CHECK(WriteFile(s->input,&q,bytes,&n,NULL) && n==bytes);
}

static Response snapshot(Session *s)
{
    Request q={NX_STATUS,NX_VERSION,NX_FULL,++s->sent};
    send_request(s,q,sizeof q);
    Response reply={0};
    DWORD n;
    if(!ReadFile(s->output,&reply,sizeof reply,&n,NULL) || n!=sizeof reply){
        WaitForSingleObject(s->child->pi.hProcess,2000);
        DWORD rc;
        GetExitCodeProcess(s->child->pi.hProcess,&rc);
        fprintf(stderr,"request %u exit %lx\n",q.sequence,rc);
        ExitProcess(1);
    }
    CHECK(!memcmp(&reply.header,&q,sizeof q));
    Status *v=&reply.status;
    CHECK(v->branch[0] && safe_text(v->branch,sizeof v->branch,0) && safe_text(v->tag,sizeof v->tag,0));
    CHECK(safe_text(v->root,sizeof v->root,1) && v->root[0]=='/' &&
          !memcmp(v->gitdir,".git",5) && !v->prefix[0]);
    WCHAR path[MAX_PATH];
    CHECK(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,v->root,-1,path,MAX_PATH)>0);
    for(WCHAR *p=path;*p;p++) if(*p=='/') *p='\\';
    CHECK(!wcscmp(path,cwd+wcslen(session.entry[0].base)));
    CHECK((unsigned)v->staged<2 && (unsigned)v->stashed<2 && v->ahead>=-1 && v->behind>=-1);
    CHECK(reply.show_dirty==1 && !reply.dirty && !strcmp(reply.default_branch,"main"));
    return reply;
}

static Status existing(void)
{
    static const int queries[]={0,1,2,3,4,5,6,7,8,9,10};
    Status v={0};
    for(size_t j=0;j<ARRAYSIZE(queries);j++){
        int i=queries[j],pid=0;
        WCHAR line[256];
        CHECK(swprintf_s(line,ARRAYSIZE(line),L"\"git\" %ls",prompt_args[i])>0);
        HANDLE r,w;
        CHECK(CreatePipe(&r,&w,NULL,8192));
        HANDLE handles[3]={NULL,w,NULL};
        ULONG kind[3]={0,NS_WRITER,0};
        BOOL handled=FALSE;
        Launch *child=prompt_git(L"\\git.exe",line,environment,kind,handles,&pid,&handled);
        CHECK(handled && child && child->prompt_bound);
        CHECK(CloseHandle(w) && ns_resume(child,pid));
        DWORD code=ns_wait(child);
        ns_release(child);
        char buf[4096];
        DWORD n=0,got;
        CHECK(PeekNamedPipe(r,NULL,0,NULL,&n,NULL) || GetLastError()==ERROR_BROKEN_PIPE);
        CHECK(n<sizeof buf && (!n || (ReadFile(r,buf,n,&got,NULL) && got==n)));
        CHECK(CloseHandle(r));
        CHECK(!n || (buf[n-1]=='\n' && !memchr(buf,0,n)));
        buf[n?n-1:0]=0;
        switch(i){
        case 0: CHECK(!code && !strcpy_s(v.gitdir,sizeof v.gitdir,buf)); break;
        case 1: CHECK(!code && !strcmp(buf,"true")); break;
        case 2: CHECK(!code && !n); break;
        case 8: CHECK(!code && !strcmp(buf,"main")); break;
        case 3: CHECK(code<=1 && !n); v.staged=(int)code; break;
        case 4: CHECK((code==1 && !n) || (!code && n)); v.stashed=!code; break;
        case 5:
            if(code==128 && !n) v.ahead=v.behind=-1;
            else{
                CHECK(!code);
                char *state=NULL;
                for(char *p=strtok_s(buf,"\n",&state);p;p=strtok_s(NULL,"\n",&state)){
                    CHECK(*p=='>' || *p=='<');
                    if(*p=='>') v.ahead++;
                    else v.behind++;
                }
            }
            break;
        case 6:
            CHECK((code==128 && !n) || (!code && n));
            CHECK(!strcpy_s(v.tag,sizeof v.tag,buf));
            break;
        case 7: CHECK(!code && !strcpy_s(v.branch,sizeof v.branch,buf)); break;
        case 9: CHECK(!code && !strcpy_s(v.prefix,sizeof v.prefix,buf)); break;
        case 10: CHECK(!code && !strcpy_s(v.root,sizeof v.root,buf)); break;
        }
    }
    return v;
}

static void show(const Status *v)
{
    printf("%s %s %s %s [%s] %d %d %d %d\n",v->branch,v->root,v->gitdir,v->prefix,
           v->tag,v->staged,v->stashed,v->ahead,v->behind);
    fflush(stdout);
}

static void compare(const Status *a,const Status *b)
{
    if(memcmp(a,b,sizeof *a)){
        show(a);
        show(b);
        CHECK(FALSE);
    }
}

static void negative(void)
{
    Session keeper=connect_session();
    Status ref=snapshot(&keeper).status;
    for(int i=0;i<6;i++){
        Session s=connect_session();
        Request q={NX_STATUS,NX_VERSION,NX_SNAPSHOT,1};
        DWORD bytes=sizeof q;
        switch(i){
        case 0: q.magic++; break;
        case 1: q.version++; break;
        case 2: q.op++; break;
        case 3: q.sequence++; break;
        case 4: bytes--; break;
        case 5: {
            Response r=snapshot(&s);
            compare(&ref,&r.status);
            break;
        }
        }
        send_request(&s,q,bytes);
        CHECK(CloseHandle(s.input));
        s.input=NULL;
        CHECK(WaitForSingleObject(s.child->pi.hProcess,5000)==WAIT_OBJECT_0);
        DWORD n=0;
        CHECK(!PeekNamedPipe(s.output,NULL,0,NULL,&n,NULL) && GetLastError()==ERROR_BROKEN_PIPE);
        disconnect(&s,111);
        Response r=snapshot(&keeper);
        compare(&ref,&r.status);
    }
    Session orphan=connect_session();
    Response last=snapshot(&orphan);
    compare(&ref,&last.status);
    CHECK(warm_owned(orphan.child,image));
    HANDLE witness;
    CHECK(DuplicateHandle(GetCurrentProcess(),orphan.child->pi.hProcess,GetCurrentProcess(),&witness,
                          SYNCHRONIZE,FALSE,0));
    ns_release(orphan.child);
    CHECK(WaitForSingleObject(witness,3000)==WAIT_OBJECT_0);
    CHECK(CloseHandle(witness) && CloseHandle(orphan.input) && CloseHandle(orphan.output));
    last=snapshot(&keeper);
    compare(&ref,&last.status);
    disconnect(&keeper,0);
    puts("rejected=6 independent=ok job_close=ok eof=ok");
}

static void resources(Session *s,const Response *r)
{
    DWORD handles;
    PROCESS_MEMORY_COUNTERS_EX mem={0};
    HANDLE p=s->child->pi.hProcess;
    CHECK(GetProcessHandleCount(p,&handles));
    CHECK(GetProcessMemoryInfo(p,(PROCESS_MEMORY_COUNTERS *)&mem,sizeof mem));
    printf("usage %u live=%llu handles=%lu privateKiB=%zu workingKiB=%zu\n",s->sent,
           (unsigned long long)r->live,handles,mem.PrivateUsage/1024,mem.WorkingSetSize/1024);
}

static void stress(void)
{
    Session s=connect_session();
    Response first=snapshot(&s);
    resources(&s,&first);
    while(s.sent<NX_LIMIT){
        Response r=snapshot(&s);
        compare(&first.status,&r.status);
        CHECK(first.live==r.live);
        if(s.sent==16 || s.sent==256 || s.sent==NX_LIMIT-1) resources(&s,&r);
    }
    CHECK(WaitForSingleObject(s.child->pi.hProcess,5000)==WAIT_OBJECT_0);
    disconnect(&s,0);
    printf("limit=%d ok\n",NX_LIMIT);
}

static void changes(void)
{
    Session s=connect_session();
    do{
        Response r=snapshot(&s);
        Status v=existing();
        compare(&v,&r.status);
        show(&v);
    }while(getchar()=='\n');
    disconnect(&s,0);
}

static void benchmark(void)
{
    Session live=connect_session();
    Response first=snapshot(&live);
    Status ref=existing();
    compare(&ref,&first.status);
    puts("sample,mode,pool_ms,once_first_ms,once_exit_ms,daemon_ms");
    for(int i=-4;i<80;i++){
        BOOL seed=(i&1)!=0;
        BOOL early=(i&2)!=0;
        long long t0=0,t1=0;
        Response hot;
        if(early){
            t0=tick();
            hot=snapshot(&live);
            t1=tick();
        }
        if(seed){
            prompt_seed(FALSE);
            CHECK(prompt_slots[0] && prompt_slots[1]);
            Sleep(120);
        }
        long long a=tick();
        Status v=existing();
        long long b=tick();
        compare(&ref,&v);
        if(!early){
            t0=tick();
            hot=snapshot(&live);
            t1=tick();
        }
        compare(&ref,&hot.status);
        long long x=tick();
        Session once=connect_session();
        Response fresh=snapshot(&once);
        long long y=tick();
        disconnect(&once,0);
        long long z=tick();
        compare(&ref,&fresh.status);
        if(i>=0){
            printf("%d,%s,%.6f,%.6f,%.6f,%.6f\n",i,seed?"seed":"demand",
                   (b-a)*scale,(y-x)*scale,(z-y)*scale,(t1-t0)*scale);
            fflush(stdout);
        }
    }
    disconnect(&live,0);
}

int main(int argc,char **argv)
{
    CHECK(argc==2);
    initialize();
    if(!strcmp(argv[1],"changes")) changes();
    else if(!strcmp(argv[1],"security")) negative();
    else if(!strcmp(argv[1],"stress")) stress();
    else if(!strcmp(argv[1],"bench")) benchmark();
    else return 2;
    return 0;
}
