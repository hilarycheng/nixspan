#pragma once
#include "nt-process.h"
#ifdef NX_LIFE_HOST
#include "lifecycle/host.h"
#endif
#include "launch-checks.h"

/* Resolve the Win32 Local\ mapping for a Native child. SSH runs in session 0. */
static inline BOOL local_section_path(WCHAR *path,size_t count,const WCHAR *name)
{
    DWORD session;
    if(wcsncmp(name,L"Local\\",6) || !ProcessIdToSessionId(GetCurrentProcessId(),&session))
        return FALSE;
    if(!session)
        return swprintf_s(path,count,L"\\BaseNamedObjects\\%ls",name+6)>=0;
    return swprintf_s(path,count,L"\\Sessions\\%lu\\BaseNamedObjects\\%ls",session,name+6)>=0;
}

static inline NTSTATUS start_native_at(PROCESS_INFORMATION *pi, const WCHAR *path, WCHAR *environment,const WCHAR *command,UNICODE_STRING *ticket,const WCHAR *cwd,const WCHAR *shell)
{
    UNICODE_STRING file={0},dos,line,dir,selector;
    if(shell) RtlInitUnicodeString(&selector,shell);
    if(cwd) RtlInitUnicodeString(&dir,cwd);
    NativeProcessInfo info={ .length=sizeof(info) };
    PRTL_USER_PROCESS_PARAMETERS params=NULL;
    RtlInitUnicodeString(&dos,path);
    RtlInitUnicodeString(&line,command?command:path);
    NTSTATUS s=RtlDosPathNameToNtPathName_U_WithStatus(path,&file,NULL,NULL);
    if (s>=0) {
        s=RtlCreateProcessParametersEx(&params,&dos,NULL,cwd?&dir:NULL,&line,environment,NULL,NULL,shell?&selector:NULL,ticket,1);
        if (s>=0) {
#ifdef NX_LIFE_HOST
            life_before_create=life_now();
#endif
            s=RtlCreateUserProcess(&file,0,params,NULL,NULL,NULL,FALSE,NULL,NULL,&info);
#ifdef NX_LIFE_HOST
            life_after_create=life_now();
#endif
            RtlDestroyProcessParameters(params);
        }
        RtlFreeUnicodeString(&file);
    }
    if(s<0) return s;
    pi->hProcess=info.process; pi->hThread=info.thread;
    pi->dwProcessId=HandleToULong(info.pid); pi->dwThreadId=HandleToULong(info.tid);
    return 0;
}

static inline NTSTATUS start_native(PROCESS_INFORMATION *pi,const WCHAR *path,WCHAR *environment,
                                    const WCHAR *command,UNICODE_STRING *ticket)
{
    return start_native_at(pi,path,environment,command,ticket,NULL,NULL);
}
