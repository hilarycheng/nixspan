/* groff's pipeline interface for the installed terminal devices.
   Keep helper selection independent of the working directory and PATH.
   Each child gets exactly three streams.  No pipe writer may survive its
   stage or a downstream reader can wait indefinitely for EOF. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pipeline.h"

/* The terminal package has no shell spooler.  A request for one fails
   the same allowlist check as an unavailable device preprocessor. */
char *system_shell_name(void) { static char name[]="sh"; return name; }
const char *system_shell_dash_c(void) { return "-c"; }
int is_system_shell(const char *name) { return name && !strcmp(name,"sh"); }

static bool helper(char *path,const char *name)
{
    static const char *const names[]={"preconv","soelim","pic","tbl","eqn","troff","grotty"};
    for(size_t i=0;i<sizeof names/sizeof names[0];i++){
        if(strcmp(name,names[i])) continue;
        DWORD n=GetModuleFileNameA(NULL,path,MAX_PATH);
        if(!n || n>=MAX_PATH) return false;
        char *leaf=strrchr(path,'\\');
        if(!leaf || (leaf-path)+strlen(name)+6>MAX_PATH) return false;
        sprintf(leaf+1,"%s.exe",name);
        return true;
    }
    return false;
}

/* The front end supplies an argv, not command-line text.  Quote every
   word for the Windows CRT, including empty strings and trailing '\'. */
static bool arguments(char *line,size_t size,char *const *argv)
{
    char *out=line,*end=line+size-1;
    for(;*argv;argv++){
        if(end-out<3) return false;
        if(out!=line) *out++=' ';
        *out++='"';
        const char *p=*argv;
        for(;;){
            size_t n=strspn(p,"\\");
            p+=n;
            if(*p=='"' || !*p) n=n*2+(*p=='"');
            if(n>=(size_t)(end-out)) return false;
            memset(out,'\\',n);
            out+=n;
            if(!*p) break;
            *out++=*p++;
        }
        *out++='"';
    }
    *out=0;
    return true;
}

static HANDLE spawn_stage(char **argv,HANDLE in,HANDLE out)
{
    char path[MAX_PATH],line[32767];
    if(!helper(path,argv[0]) || !arguments(line,sizeof line,argv)) return NULL;
    HANDLE process=NULL;
    HANDLE handles[3]={in,out,GetStdHandle(STD_ERROR_HANDLE)},streams[3]={0};
    STARTUPINFOEXA info={0};
    PROCESS_INFORMATION pi={0};
    SIZE_T size=0;
    bool ready=false;
    InitializeProcThreadAttributeList(NULL,1,0,&size);
    if(!size || size>65536) return NULL;
    info.lpAttributeList=malloc(size);
    if(!info.lpAttributeList || !InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&size)) goto done;
    ready=true;
    HANDLE self=GetCurrentProcess();
    for(int i=0;i<3;i++)
        if(!handles[i] || handles[i]==INVALID_HANDLE_VALUE ||
           !DuplicateHandle(self,handles[i],self,&streams[i],0,TRUE,DUPLICATE_SAME_ACCESS)) goto done;
    info.StartupInfo.cb=sizeof info;
    info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    info.StartupInfo.hStdInput=streams[0];
    info.StartupInfo.hStdOutput=streams[1];
    info.StartupInfo.hStdError=streams[2];
    if(UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                 streams,sizeof streams,NULL,NULL) &&
       CreateProcessA(path,line,NULL,NULL,TRUE,EXTENDED_STARTUPINFO_PRESENT,NULL,NULL,&info.StartupInfo,&pi)){
        process=pi.hProcess;
        CloseHandle(pi.hThread);
    }
done:
    for(int i=0;i<3;i++) if(streams[i]) CloseHandle(streams[i]);
    if(ready) DeleteProcThreadAttributeList(info.lpAttributeList);
    free(info.lpAttributeList);
    return process;
}

static int finish(HANDLE process)
{
    DWORD code;
    bool ok=WaitForSingleObject(process,INFINITE)==WAIT_OBJECT_0 &&
            GetExitCodeProcess(process,&code) && code==0;
    CloseHandle(process);
    return !ok;
}

int run_pipeline(int count,char ***commands,bool versions)
{
    if(count<1 || count>MAX_COMMANDS) return 1;
    HANDLE children[MAX_COMMANDS],input=NULL;
    int n=0,result=0;
    for(int i=0;i<count;i++){
        HANDLE read_end=NULL,write_end=NULL,child=NULL;
        if(versions || i+1==count || CreatePipe(&read_end,&write_end,NULL,0))
            child=spawn_stage(commands[i],input?input:GetStdHandle(STD_INPUT_HANDLE),
                              write_end?write_end:GetStdHandle(STD_OUTPUT_HANDLE));
        if(input) CloseHandle(input);
        if(write_end) CloseHandle(write_end);
        input=read_end;
        if(!child){
            fprintf(stderr,"groff: cannot start installed helper '%s'\n",commands[i][0]);
            if(input) CloseHandle(input);
            /* A producer can still be blocked on terminal input. */
            for(int j=0;j<n;j++) TerminateProcess(children[j],1);
            result=1;
            break;
        }
        if(versions) result|=finish(child);
        else children[n++]=child;
    }
    for(int i=0;i<n;i++) result|=finish(children[i]);
    return result;
}
