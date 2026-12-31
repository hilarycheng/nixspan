#define _CRT_SECURE_NO_WARNINGS
#include "internal.h"
#include "core/tool-exec.h"
#include "core/client-send.h"
#include "core/shebang.h"
#include "core/notice.h"
API NtResumeThread(HANDLE,PULONG);
NTSYSAPI BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING,PCUNICODE_STRING,BOOLEAN);
int rt_pack(char *const [],char *const [],UNICODE_STRING *,WCHAR **);

HANDLE rt_tcp_channel(void)
{
    if(!rt_endpoint.server) return NULL;
    HANDLE pipe=rt_connect();
    if(!pipe) return NULL;
    BYTE req[536]={'N','X','P','1',16,1},proof[NX_KEY];
    if(rt_exchange(pipe,req,sizeof req,1) && rt_exchange(pipe,proof,sizeof proof,0) &&
       !memcmp(proof,rt_endpoint.key,NX_KEY)) return pipe;
    NtClose(pipe);
    return NULL;
}

int rt_resolve_host(const char *name,unsigned char *result)
{
    size_t n=strlen(name);
    if(!n || n>=256 || !rt_endpoint.server) return -1;
    HANDLE pipe=rt_connect();
    if(!pipe) return -1;
    BYTE req[536]={'N','X','P','1',15,1},proof[NX_KEY],query[256]={0},ack=1;
    memcpy(query,name,n);
    int ok=rt_exchange(pipe,req,sizeof req,1) &&
        rt_exchange(pipe,proof,sizeof proof,0) && !memcmp(proof,rt_endpoint.key,NX_KEY) &&
        rt_exchange(pipe,query,sizeof query,1) && rt_exchange(pipe,result,1+64*17,0);
    if(ok) rt_exchange(pipe,&ack,1,1);
    NtClose(pipe);
    return ok && result[0]<=64 ? 0:-1;
}

/* An already-forked server may keep its bounded job only after the
   broker authenticates this clone and the issuing tool's live lease. */
int rt_service_detach(void)
{
    if(!rt_endpoint.server) return fail(EPERM);
    HANDLE pipe=rt_connect();
    if(!pipe) return fail(EIO);
    BYTE req[536]={'N','X','P','1',17,1},proof[NX_KEY],ack=1,result=0;
    int ok=rt_exchange(pipe,req,sizeof req,1) &&
        rt_exchange(pipe,proof,sizeof proof,0) && !memcmp(proof,rt_endpoint.key,NX_KEY) &&
        rt_exchange(pipe,&ack,1,1) && rt_exchange(pipe,&result,1,0);
    if(ok) rt_exchange(pipe,&ack,1,1);
    NtClose(pipe);
    if(!ok || result!=1) return fail(EPERM);
    rt_tty_detach();
    rt_drop_control();
    return 0;
}

static _Noreturn void wait_image(pid_t id)
{
    int status;
    if(waitpid(id,&status,0)!=id) _exit(126);
    if(WIFSIGNALED(status)) rt_exit_signal(WTERMSIG(status));
    _exit(WIFEXITED(status)?WEXITSTATUS(status):126);
}

static int launch_image(const char *name,char *const argv[],char *const envp[],int spawn,const TtyPort *tty)
{
    UNICODE_STRING image,dos,line,dir;
    WCHAR *env;
    static ClientRequest request;
    if(!spawn && argv && argv[0] && rt_console_image(name,request.image,NULL)){
        ClientKey key;
        if(rt_console_streams(&key,&request) || rt_pack(argv,envp,&line,&env)) return -1;
        ULONG n=RtlGetCurrentDirectory_U(sizeof request.cwd,request.cwd);
        if(n<6 || n>=sizeof request.cwd || line.Length>=sizeof request.line) return fail(E2BIG);
        request.cwd[n/2]=0;
        memcpy(request.line,line.Buffer,line.Length+sizeof(WCHAR));
        size_t size=0;
        while(size+1<CLIENT_UNITS && (env[size] || env[size+1])) size++;
        if(size+1>=CLIENT_UNITS) return fail(E2BIG);
        memcpy(request.environment,env,(size+2)*sizeof(WCHAR));
        _exit(rt_send_client(key,&request,sizeof request));
    }
    /* Resolve scripts through installed interpreters. Keep the script
       path and arguments as separate words, including leading dashes. */
    char *script[1025];
    int same=0,slot=rt_vacancy();
    if(slot<0) return -1;
    int kind=rt_shell_image && name && argv && argv[0]?rt_script_kind(name):0;
prepare:
    if(kind){
        const char *interpreter=kind==NS_PYTHON?"/bin/python":kind==NS_PYTHON3?"/bin/python3":"/bin/bash";
        size_t out=0;
        script[out++]=kind==NS_SH || kind==NS_SH_E?"sh":(char *)interpreter+5;
        if(kind==NS_SH_E || kind==NS_BASH_E) script[out++]="-e";
        script[out++]="--";
        script[out++]=(char *)name;
        for(size_t i=1;argv[i];i++){
            if(out>=1024) return fail(E2BIG);
            script[out++]=argv[i];
        }
        script[out]=NULL;
        argv=script;
        name=interpreter;
    }
    if(rt_pack(argv,envp,&line,&env)) return -1;
    if(rt_lock_image(name,&image,&dos,&dir,&same)){
        if(!kind && errno==ENOENT && (kind=rt_bin_script(name,NULL))>0) goto prepare;
        /* ENOEXEC tells Bash to interpret arbitrary text itself. A rejected
           local file has no execute permission in the mounted shell. */
        if(errno==ENOEXEC && rt_shell_image){
            if(access(name,F_OK)) return -1;
            return fail(EACCES);
        }
        return -1;
    }
    /* env and the installed interpreters need the shell descriptor map
       for nested exec, including the console broker for wget and curl.
       Match installed commands only, never a local file with that leaf. */
    const char *cmd=!strncmp(name,"/usr/bin/",9)?name+4:name;
    UNICODE_STRING selector;
    const WCHAR *shell=NULL;
    if(rt_shell_image && rt_mounts.count){
        if(!strncmp(cmd,"/bin/",5)) shell=rt_shell_command(cmd+5);
        if(shell || !strcmp(cmd,"/bin/env") || !strcmp(cmd,"/bin/env.exe") ||
           !strcmp(cmd,"/bin/zsh") || !strcmp(cmd,"/bin/zsh.exe")) same=1;
    }
    if(shell) RtlInitUnicodeString(&selector,shell);
    if(rt_endpoint.server && !same && !client_command(name) &&
       (!strncmp(name,"/bin/",5) || !strncmp(name,"/usr/bin/",9))){
        int id=rt_dispatch(slot,dos,dir,line,env,spawn,tty,NULL);
        rt_unlock_image();
        if(id<0 || spawn) return id;
        rt_drop_fds();
        wait_image(id);
    }
    PRTL_USER_PROCESS_PARAMETERS params=NULL;
    static NativeProcessInfo child;
    UNICODE_STRING data;
    /* A background job has no access to the parent shell's streams or handles. */
    TtyPort port={0};
    int inherit=spawn?rt_clean_handles():rt_begin_transfer(&data,same,name);
    if(inherit<0){rt_unlock_image();return -1;}
    /* An alias such as env can receive the descriptor map, but never the
       session extension. Compare the locked destination with our own image. */
    if(!spawn && !tty && shell && RtlEqualUnicodeString(rt_shell_image,&dos,FALSE))
        rt_continue_shell(&data);
    if(tty){
        port=*tty;
        port.magic=TTY_MAGIC;
        port.parent=(ULONG)getpid();
        rt_tty_inherit(&port,TRUE);
        data.Buffer=(PWSTR)&port;
        data.MaximumLength=data.Length=sizeof port;
        inherit=1;
    }
    NTSTATUS s=RtlCreateProcessParametersEx(&params,&dos,NULL,&dir,&line,env,NULL,NULL,shell?&selector:NULL,
        spawn && !tty?NULL:&data,1);
    if(s>=0){
        child.length=sizeof child;
        s=RtlCreateUserProcess(&image,OBJ_CASE_INSENSITIVE,params,NULL,NULL,NULL,(BOOLEAN)inherit,NULL,NULL,&child);
        RtlDestroyProcessParameters(params);
    }
    if(tty) rt_tty_inherit(&port,FALSE);
    if(!spawn) rt_end_transfer();
    if(s<0){
        rt_unlock_image();
        return fail((ULONG)s==0xc0000022?EACCES:ENOEXEC);
    }
    pid_t id=rt_record(slot,&child);
    static struct {
        NTSTATUS code;
        PVOID teb;
        HANDLE pid,tid;
        ULONG_PTR affinity;
        LONG priority,base;
    } thread;
    static struct { UNICODE_STRING value; WCHAR buf[4096]; } actual;
    if(NtQueryInformationThread(child.thread,(THREADINFOCLASS)0,&thread,sizeof thread,NULL)<0 ||
       thread.pid!=child.pid || thread.tid!=child.tid ||
       NtQueryInformationProcess(child.process,(PROCESSINFOCLASS)43,&actual,sizeof actual,NULL)<0 ||
       !RtlEqualUnicodeString(&actual.value,&dos,TRUE)) _exit(115);
    if(!spawn) rt_drop_fds();
    ULONG old;
    if(NtResumeThread(child.thread,&old)!=0 || old!=1) _exit(116);
    NtClose(child.thread);
    rt_unlock_image();
    if(spawn) return id;
    wait_image(id);
}

/* The worker protocol accepts installed Native tools only. Shells, scripts
   and Windows programs must go through the normal exec path. */
pid_t rt_spawn_tool(const char *name,char *const argv[],char *const envp[],const int *sources,int count)
{
    if(count!=RT_FDS) return fail(EINVAL);
    if(!rt_endpoint.server || !rt_shell_image || !rt_mounts.count || client_command(name))
        return fail(ENOTSUP);
    const char *cmd=!strncmp(name,"/usr/bin/",9)?name+4:name;
    if(strncmp(cmd,"/bin/",5) || rt_shell_command(cmd+5) ||
       !strcmp(cmd,"/bin/env") || !strcmp(cmd,"/bin/env.exe") ||
       !strcmp(cmd,"/bin/zsh") || !strcmp(cmd,"/bin/zsh.exe")) return fail(ENOTSUP);
    UNICODE_STRING image,dos,dir,line;
    WCHAR *env;
    int slot=rt_vacancy(),same=0;
    if(slot<0 || rt_clean_handles() || rt_pack(argv,envp,&line,&env)) return -1;
    if(rt_lock_image(name,&image,&dos,&dir,&same)){
        if(errno==ENOENT && rt_bin_script(name,NULL)>0) return fail(ENOTSUP);
        return -1;
    }
    int id=same?fail(ENOTSUP):rt_dispatch(slot,dos,dir,line,env,1,NULL,sources);
    rt_unlock_image();
    return id;
}

/* Launch an installed module with copied stdio, retaining the caller's
   descriptors for repeated invocations. Never use a host path or fork. */
pid_t rt_run_tool(const char *name,char *const argv[])
{
    UNICODE_STRING image,dos,dir,line;
    WCHAR *env;
    if(strncmp(name,"/bin/",5) || rt_tool_lookup()) return fail(EACCES);
    int slot=rt_vacancy();
    if(slot<0 || rt_pack(argv,environ,&line,&env) ||
       rt_lock_image(name,&image,&dos,&dir,NULL)) return -1;
    int id=rt_dispatch(slot,dos,dir,line,env,0,NULL,NULL);
    rt_unlock_image();
    return id;
}

int execve(const char *name,char *const argv[],char *const envp[])
{
    return launch_image(name,argv,envp,0,NULL);
}

static int search_image(const char *file,char *const argv[],int spawn,const TtyPort *tty)
{
    if(!file || !*file) return fail(ENOENT);
    size_t n=0;
    for(;file[n];n++){
        if(n>=4095) return fail(ENAMETOOLONG);
        if(file[n]=='/' || file[n]=='\\') return launch_image(file,argv,environ,spawn,tty);
    }
    int suffix=1;
    for(size_t i=0;i<n;i++){
        if(file[i]==':') return fail(EINVAL);
        if(file[i]=='.') suffix=0;
    }
    const char *list=getenv("PATH");
    if(!list) return fail(ENOENT);
    static char candidate[4096];
    int denied=0;
    while(*list){
        const char *dir=list;
        if(((dir[0]>='A' && dir[0]<='Z') || (dir[0]>='a' && dir[0]<='z')) &&
           dir[1]==':' && (dir[2]=='/' || dir[2]=='\\')) list+=2;
        while(*list && *list!=':') ++list;
        size_t len=(size_t)(list-dir);
        if(*list) list++;
        if(!len || !(dir[0]=='/' || (len>=3 && dir[1]==':' && (dir[2]=='/' || dir[2]=='\\')))){
            denied=1;
            continue;
        }
        int unsafe=0;
        for(size_t i=0;i<len;){
            size_t start=i;
            while(i<len && dir[i]!='/' && dir[i]!='\\') ++i;
            if((i-start==1 && dir[start]=='.') ||
               (i-start==2 && dir[start]=='.' && dir[start+1]=='.')) unsafe=1;
            if(i<len) ++i;
        }
        if(unsafe){denied=1;continue;}
        if(len+n+2+(suffix?4:0)>sizeof candidate) return fail(ENAMETOOLONG);
        volatile char *dst=candidate;
        for(size_t i=0;i<len;i++) dst[i]=dir[i];
        dst[len++]='/';
        for(size_t i=0;i<=n;i++) dst[len+i]=file[i];
        if(suffix){
            dst[len+n]='.';
            dst[len+n+1]='e';
            dst[len+n+2]='x';
            dst[len+n+3]='e';
            dst[len+n+4]=0;
        }
        int id=launch_image(candidate,argv,environ,spawn,tty);
        if(id<0 && suffix && errno==ENOENT && rt_mounts.count){
            /* Preserve .exe precedence. Retry only a missing candidate. */
            dst[len+n]=0;
            id=launch_image(candidate,argv,environ,spawn,tty);
        }
        if(id>=0) return id;
        if(errno==EACCES) denied=1;
        else if(errno!=ENOENT && errno!=ENOTDIR) return -1;
    }
    return fail(denied?EACCES:ENOENT);
}

int execvp(const char *file,char *const argv[]){return search_image(file,argv,0,NULL);}
pid_t rt_spawnvp(const char *file,char *const argv[],const TtyPort *tty){return search_image(file,argv,1,tty);}
