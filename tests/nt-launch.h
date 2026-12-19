#pragma once
#include "nt-process.h"
#include "output.h"
static BYTE user[SECURITY_MAX_SID_SIZE];
static DWORD level;

/* Resolve the Win32 Local\ mapping for a Native child. SSH runs in session 0. */
static BOOL local_section_path(WCHAR *path,size_t count,const WCHAR *name)
{
    DWORD session;
    if(wcsncmp(name,L"Local\\",6) || !ProcessIdToSessionId(GetCurrentProcessId(),&session))
        return FALSE;
    if(!session)
        return swprintf_s(path,count,L"\\BaseNamedObjects\\%ls",name+6)>=0;
    return swprintf_s(path,count,L"\\Sessions\\%lu\\BaseNamedObjects\\%ls",session,name+6)>=0;
}

static BOOL ordinary(HANDLE proc, BOOL parent)
{
    HANDLE token;
    if (!OpenProcessToken(proc,TOKEN_QUERY,&token)) return FALSE;
    DWORD size;
    TOKEN_ELEVATION e;
    union { TOKEN_MANDATORY_LABEL label; BYTE space[256]; } il={0};
    union { TOKEN_USER info; BYTE space[256]; } u={0};
    BOOL ok=GetTokenInformation(token,TokenElevation,&e,sizeof(e),&size) && !e.TokenIsElevated &&
        GetTokenInformation(token,TokenIntegrityLevel,&il,sizeof(il),&size) &&
        GetTokenInformation(token,TokenUser,&u,sizeof(u),&size);
    if (ok) {
        PSID sid=il.label.Label.Sid;
        DWORD rid=*GetSidSubAuthority(sid,*GetSidSubAuthorityCount(sid)-1);
        if (parent) {
            level=rid;
            ok=rid==SECURITY_MANDATORY_MEDIUM_RID && CopySid(sizeof(user),user,u.info.User.Sid);
        } else ok=rid==level && EqualSid(user,u.info.User.Sid);
    }
    CloseHandle(token);
    return ok;
}

static BOOL create_nt(PROCESS_INFORMATION *pi, const WCHAR *path, WCHAR *environment,const WCHAR *command)
{
    UNICODE_STRING file={0}, dos,line;
    NativeProcessInfo info={ .length=sizeof(info) };
    PRTL_USER_PROCESS_PARAMETERS params=NULL;
    RtlInitUnicodeString(&dos,path);
    RtlInitUnicodeString(&line,command?command:path);
    const char *where="path";
    NTSTATUS s=RtlDosPathNameToNtPathName_U_WithStatus(path,&file,NULL,NULL);
    if (s>=0) {
        where="arguments";
        s=RtlCreateProcessParametersEx(&params,&dos,NULL,NULL,&line,environment,NULL,NULL,NULL,NULL,1);
        if (s>=0) {
            where="RtlCreateUserProcess";
            s=RtlCreateUserProcess(&file,0,params,NULL,NULL,NULL,FALSE,NULL,NULL,&info);
            RtlDestroyProcessParameters(params);
        }
        RtlFreeUnicodeString(&file);
    }
    if (s<0) {
        print_utf8(stderr,"%s failed with NTSTATUS 0x%08lX\n",where,(ULONG)s);
        return FALSE;
    }
    pi->hProcess=info.process; pi->hThread=info.thread;
    pi->dwProcessId=HandleToULong(info.pid); pi->dwThreadId=HandleToULong(info.tid);
    return TRUE;
}

static BOOL owned_image(const PROCESS_INFORMATION *pi,const WCHAR *path)
{
    WCHAR actual[MAX_PATH];
    DWORD cap=MAX_PATH;
    return pi->dwProcessId && pi->dwProcessId!=GetCurrentProcessId() &&
        GetProcessId(pi->hProcess)==pi->dwProcessId && GetThreadId(pi->hThread)==pi->dwThreadId &&
        GetProcessIdOfThread(pi->hThread)==pi->dwProcessId &&
        QueryFullProcessImageNameW(pi->hProcess,0,actual,&cap) && !_wcsicmp(path,actual);
}
