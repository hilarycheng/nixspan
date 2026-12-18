#include "internal.h"
API NtResumeThread(HANDLE,PULONG);
NTSYSAPI BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING,PCUNICODE_STRING,BOOLEAN);
int rt_pack(char *const [],char *const [],UNICODE_STRING *,WCHAR **);
int rt_lock_image(const char *,UNICODE_STRING *,UNICODE_STRING *,UNICODE_STRING *);
void rt_unlock_image(void);

int execve(const char *name,char *const argv[],char *const envp[])
{
    UNICODE_STRING image,dos,line,dir;
    WCHAR *env;
    int slot=rt_vacancy();
    if(slot<0 || rt_pack(argv,envp,&line,&env) || rt_lock_image(name,&image,&dos,&dir)) return -1;
    PRTL_USER_PROCESS_PARAMETERS params=NULL;
    static NativeProcessInfo child;
    NTSTATUS s=RtlCreateProcessParametersEx(&params,&dos,NULL,&dir,&line,env,NULL,NULL,NULL,NULL,1);
    if(s>=0){
        child.length=sizeof child;
        s=RtlCreateUserProcess(&image,OBJ_CASE_INSENSITIVE,params,NULL,NULL,NULL,FALSE,NULL,NULL,&child);
        RtlDestroyProcessParameters(params);
    }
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
    ULONG old;
    if(NtResumeThread(child.thread,&old)!=0 || old!=1) _exit(116);
    NtClose(child.thread);
    rt_unlock_image();
    int status;
    if(waitpid(id,&status,0)!=id || !WIFEXITED(status)) _exit(126);
    _exit(WEXITSTATUS(status));
}
