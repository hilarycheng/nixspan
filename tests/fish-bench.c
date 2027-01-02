/* One fresh Fish process in a real Windows pseudoconsole. The PTY, shell
   and helpers belong to this test's job. Never sample unrelated sessions. */
#include <windows.h>
#include <psapi.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(expr) do { if(!(expr)){ \
    fprintf(stderr,"fish-bench line %d: %s (Win32 %lu)\n",__LINE__,#expr,GetLastError()); \
    ExitProcess(1); \
} } while(0)

static HANDLE ready,consumed,input,reader,job,child;
static LARGE_INTEGER frequency,finished;
static char frame[256*1024];
static const char *engine,*theme;
static int round_id;

/* Keep draining the output pipe during writes and ClosePseudoConsole.
   Hand the entire frame to the main thread at Fish's OSC 133 prompt end. */
static DWORD WINAPI receive(LPVOID output)
{
    char data[8192];
    DWORD n;
    size_t used=0;
    while(ReadFile(output,data,sizeof data,&n,NULL) && n){
        for(DWORD i=0;i<n;i++){
            if(used>=sizeof frame-1) return 1;
            frame[used++]=data[i];
            if((used>=8 && !memcmp(frame+used-8,"\033]133;B\a",8)) ||
               (used>=9 && !memcmp(frame+used-9,"\033]133;B\033\\",9))){
                QueryPerformanceCounter(&finished);
                frame[used]=0;
                if(!SetEvent(ready) || WaitForSingleObject(consumed,30000)!=WAIT_OBJECT_0) return 2;
                used=0;
            }
        }
    }
    return 0;
}

static void send_line(const char *line)
{
    size_t n=strlen(line);
    DWORD sent;
    CHECK(n<4096 && WriteFile(input,line,(DWORD)n,&sent,NULL) && sent==n);
}

static void prompt(LARGE_INTEGER start,const char *phase,int repo,int dirty,const char *expect)
{
    HANDLE events[]={ready,reader,child};
    DWORD status=WaitForMultipleObjects(ARRAYSIZE(events),events,FALSE,45000);
    if(status!=WAIT_OBJECT_0){
        DWORD code;
        CHECK(GetExitCodeProcess(child,&code));
        fprintf(stderr,"No %s %s prompt, wait=%lu, exit=%08lx\n",engine,theme,status,code);
        ExitProcess(2);
    }
    if(!strstr(frame,"⋊>") || strstr(frame,"Unknown command") || strstr(frame,"Failed to execute") ||
       strstr(frame,"panicked") || strstr(frame,"unknown option") ||
       !!strstr(frame,"bench-branch")!=repo || !!strstr(frame,"⨯")!=dirty ||
       (expect && !strstr(frame,expect))){
        fprintf(stderr,"Unexpected %s prompt (%zu bytes, branch=%d, dirty=%d)\n",
                engine,strlen(frame),!!strstr(frame,"bench-branch"),!!strstr(frame,"⨯"));
        ExitProcess(2);
    }
    if(phase){
        double us=(double)(finished.QuadPart-start.QuadPart)*1000000.0/(double)frequency.QuadPart;
        printf("time %s %s %d %s %.2f\n",engine,theme,round_id,phase,us);
    }
    CHECK(SetEvent(consumed));
}

static void command(const char *line,const char *phase,int repo,int dirty,const char *expect)
{
    LARGE_INTEGER start;
    QueryPerformanceCounter(&start);
    send_line(line);
    prompt(start,phase,repo,dirty,expect);
}

static void memory(const char *phase)
{
    struct processes { DWORD assigned,count; ULONG_PTR ids[64]; } p;
    _Static_assert(offsetof(struct processes,ids)==offsetof(JOBOBJECT_BASIC_PROCESS_ID_LIST,ProcessIdList),
                   "Windows job layout");
    DWORD shells=0,hosts=0;
    Sleep(200); /* Let transient prompt helpers exit before sampling. */
    CHECK(QueryInformationJobObject(job,JobObjectBasicProcessIdList,&p,sizeof p,NULL));
    CHECK(p.assigned==p.count && p.count<=ARRAYSIZE(p.ids));
    for(DWORD i=0;i<p.count;i++){
        DWORD id=(DWORD)p.ids[i];
        if(id==GetCurrentProcessId()) continue;
        HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_VM_READ,FALSE,id);
        BOOL member=FALSE;
        WCHAR path[1024];
        DWORD n=ARRAYSIZE(path);
        PROCESS_MEMORY_COUNTERS_EX info={0};
        CHECK(h && IsProcessInJob(h,job,&member) && member);
        CHECK(QueryFullProcessImageNameW(h,0,path,&n));
        CHECK(GetProcessMemoryInfo(h,(PROCESS_MEMORY_COUNTERS *)&info,sizeof info));
        CloseHandle(h);
        WCHAR *name=wcsrchr(path,L'\\');
        CHECK(name);
        const char *role="helper";
        if(!_wcsicmp(name+1,L"fish.exe")){role="fish"; shells++;}
        else if(!_wcsicmp(name+1,L"conhost.exe") || !_wcsicmp(name+1,L"OpenConsole.exe")){
            role="console"; hosts++;
        }
        printf("mem %s %s %d %s %s %zu %zu\n",engine,theme,round_id,phase,role,
               info.WorkingSetSize,info.PrivateUsage);
    }
    CHECK(shells==1 && hosts>=1);
}

static void samples(const char *phase,int repo,int dirty,int count)
{
    command("true\r",NULL,repo,dirty,NULL);
    for(int i=0;i<count;i++) command("true\r",phase,repo,dirty,NULL);
    memory(phase);
}

int wmain(int argc,WCHAR **argv)
{
    CHECK(argc==6);
    setvbuf(stdout,NULL,_IONBF,0);
    CHECK((!wcscmp(argv[1],L"msys2") || !wcscmp(argv[1],L"nixspan")) &&
          (!wcscmp(argv[2],L"light") || !wcscmp(argv[2],L"omf")));
    engine=!wcscmp(argv[1],L"msys2")?"msys2":"nixspan";
    theme=!wcscmp(argv[2],L"omf")?"omf":"light";
    round_id=_wtoi(argv[3]);
    int count=_wtoi(argv[4]);
    CHECK(round_id>0 && count>0 && count<=100 && QueryPerformanceFrequency(&frequency));
    job=CreateJobObjectW(NULL,NULL);
    CHECK(job && AssignProcessToJobObject(job,GetCurrentProcess()));
    HANDLE in,out,output;
    HPCON con;
    CHECK(CreatePipe(&in,&input,NULL,0) && CreatePipe(&output,&out,NULL,0));
    COORD size={160,32};
    CHECK(CreatePseudoConsole(size,in,out,0,&con)==S_OK);
    ready=CreateEventW(NULL,FALSE,FALSE,NULL);
    consumed=CreateEventW(NULL,FALSE,FALSE,NULL);
    CHECK(ready && consumed);
    reader=CreateThread(NULL,0,receive,output,0,NULL);
    CHECK(reader);
    STARTUPINFOEXW si={0};
    PROCESS_INFORMATION pi={0};
    SIZE_T bytes=0;
    si.StartupInfo.cb=sizeof si;
    InitializeProcThreadAttributeList(NULL,1,0,&bytes);
    CHECK(bytes>0 && bytes<=65536);
    si.lpAttributeList=malloc(bytes);
    CHECK(si.lpAttributeList && InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes));
    CHECK(UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                    con,sizeof con,NULL,NULL));
    const WCHAR *init=!strcmp(theme,"omf")?
        L"set -g theme_ignore_ssh_awareness yes; set -g fish_function_path $HOME/.config/fish/functions $fish_function_path; source $OMF_PATH/init.fish":
        L"source $NIXSPAN_PROMPT";
    WCHAR line[2048];
    CHECK(swprintf_s(line,ARRAYSIZE(line),L"\"%ls\" -N -P -i -C \"%ls\"",argv[5],init)>0);
    if(!strcmp(engine,"nixspan")) CHECK(SetEnvironmentVariableW(L"PATH",L"/bin"));
    /* A redirected MSYS2 build host can otherwise supply its pipes in
       place of ConPTY handles, even with bInheritHandles set to FALSE. */
    DWORD ids[]={STD_INPUT_HANDLE,STD_OUTPUT_HANDLE,STD_ERROR_HANDLE};
    HANDLE saved[3];
    for(int i=0;i<3;i++){
        saved[i]=GetStdHandle(ids[i]);
        CHECK(SetStdHandle(ids[i],NULL));
    }
    LARGE_INTEGER start;
    QueryPerformanceCounter(&start);
    CHECK(CreateProcessW(argv[5],line,NULL,NULL,FALSE,EXTENDED_STARTUPINFO_PRESENT,
                         NULL,NULL,&si.StartupInfo,&pi));
    for(int i=0;i<3;i++) CHECK(SetStdHandle(ids[i],saved[i]));
    CloseHandle(in);
    CloseHandle(out);
    child=pi.hProcess;
    DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    CloseHandle(pi.hThread);
    prompt(start,"first",0,0,NULL);
    command("status is-interactive; and test -t 0; and test -t 1; echo FISH-$version-$status\r",
            NULL,0,0,"FISH-4.9.3-0");
    command(!strcmp(theme,"omf")?
            "functions --details fish_prompt | string match -q '*/omf/themes/default/functions/fish_prompt.fish'; echo THEME-$status\r":
            "functions --details fish_prompt | string match -q '*/4.9.3/prompt.fish'; echo THEME-$status\r",
            NULL,0,0,"THEME-0");
    command(!strcmp(engine,"nixspan")?
            "test (command -s git) = /bin/git; echo GITBIN-$status\r":
            "contains -- (command -s git) $BENCH_GIT_BIN/git{,.exe}; echo GITBIN-$status\r",
            NULL,0,0,"GITBIN-0");
    if(!strcmp(theme,"omf"))
        command("contains -- $OMF_PATH/pkg/omf $omf_init_path; and functions -q omf.version omf.command; echo OMF-$status\r",
                NULL,0,0,"OMF-0");
    command("git --version\r",NULL,0,0,!strcmp(engine,"nixspan")?
            "git version 2.56.1":"git version 2.56.1.windows.2");
    samples("plain",0,0,count);
    command("cd '\u9999\u6e2f git'\r",NULL,1,0,NULL);
    samples("clean",1,0,count);
    command("echo change >> tracked.txt\r",NULL,1,1,NULL);
    samples("dirty",1,1,count);
    command("echo base > tracked.txt\r",NULL,1,0,NULL);
    send_line("exit 0\r");
    DWORD status;
    CHECK(WaitForSingleObject(pi.hProcess,15000)==WAIT_OBJECT_0 &&
          GetExitCodeProcess(pi.hProcess,&status) && !status);
    CloseHandle(pi.hProcess);
    CloseHandle(input);
    ClosePseudoConsole(con);
    CHECK(WaitForSingleObject(reader,5000)==WAIT_OBJECT_0 &&
          GetExitCodeThread(reader,&status) && !status);
    CloseHandle(ready);
    CloseHandle(consumed);
    CloseHandle(output);
    CloseHandle(reader);
    CloseHandle(job);
    return 0;
}
