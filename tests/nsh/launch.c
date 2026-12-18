#include "terminal.h"
#include "internal.h"
API NtResumeThread(HANDLE,PULONG);
int start_image(int which,int endpoint)
{
    int slot=rt_vacancy();
    if(slot<0 || (endpoint>=0 && rt_clean_handles())) return -1;
    HANDLE h=rt_pipe_handle(endpoint);
    if(endpoint!=-1 && !h) return fail(EBADF);
    static WCHAR path[MAX_PATH],arg[17];
    static UNICODE_STRING file,dos,line;
    static PRTL_USER_PROCESS_PARAMETERS params;
    static NativeProcessInfo v;
    static ULONG old;
    UNICODE_STRING src=NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters->ImagePathName;
    unsigned n=src.Length/2;
    while(n && src.Buffer[n-1]!=L'\\') --n;
    if(!n || n>=MAX_PATH-20 || (unsigned)which>RECV) return fail(EIO);
    for(unsigned j=0;j<n;++j) path[j]=((volatile WCHAR *)src.Buffer)[j];
    const char *s=names[which]+2;
    while(*s && n<MAX_PATH-1) path[n++]=(WCHAR)*s++;
    if(n>=MAX_PATH) return fail(EIO);
    path[n]=0;
    RtlInitUnicodeString(&dos,path);
    for(unsigned j=0;j<16;++j) arg[j]=L"0123456789abcdef"[((ULONG_PTR)h>>(60-j*4))&15];
    RtlInitUnicodeString(&line,arg);
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&file,NULL,NULL)<0) return fail(EIO);
    NTSTATUS st=RtlCreateProcessParametersEx(&params,&dos,NULL,NULL,&line,NULL,NULL,NULL,NULL,NULL,1);
    if(st>=0){
        v.length=sizeof(v);
        if(h && rt_inherit(h,TRUE)) _exit(117);
        st=RtlCreateUserProcess(&file,0,params,NULL,NULL,NULL,h!=NULL,NULL,NULL,&v);
        if(h && rt_inherit(h,FALSE)) _exit(118);
        RtlDestroyProcessParameters(params);
    }
    RtlFreeUnicodeString(&file);
    if(st<0) return fail(EIO);
    pid_t id=rt_record(slot,&v);
    static struct {
        NTSTATUS code;
        PVOID teb;
        HANDLE pid,tid;
        ULONG_PTR affinity;
        LONG priority,base;
    } first;
    if(NtQueryInformationThread(v.thread,(THREADINFOCLASS)0,&first,sizeof(first),NULL)<0 ||
       first.pid!=v.pid || first.tid!=v.tid) _exit(115);
    if(NtResumeThread(v.thread,&old)!=0 || old!=1) _exit(116);
    NtClose(v.thread);
    return id;
}
