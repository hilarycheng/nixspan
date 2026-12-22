#pragma once
#include <windows.h>
#include <wchar.h>

typedef struct { BYTE user[SECURITY_MAX_SID_SIZE]; DWORD level; } LaunchUser;

static inline BOOL ordinary_user(LaunchUser *identity,HANDLE proc, BOOL parent)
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
            identity->level=rid;
            ok=rid==SECURITY_MANDATORY_MEDIUM_RID && CopySid(sizeof(identity->user),identity->user,u.info.User.Sid);
        } else ok=rid==identity->level && EqualSid(identity->user,u.info.User.Sid);
    }
    CloseHandle(token);
    return ok;
}

static inline BOOL owned_image(const PROCESS_INFORMATION *pi,const WCHAR *path)
{
    WCHAR actual[MAX_PATH];
    DWORD cap=MAX_PATH;
    return pi->dwProcessId && pi->dwProcessId!=GetCurrentProcessId() &&
        GetProcessId(pi->hProcess)==pi->dwProcessId && GetThreadId(pi->hThread)==pi->dwThreadId &&
        GetProcessIdOfThread(pi->hThread)==pi->dwProcessId &&
        QueryFullProcessImageNameW(pi->hProcess,0,actual,&cap) && !_wcsicmp(path,actual);
}

static inline BOOL verified_pe(HANDLE image,WORD subsystem,BOOL allow_links)
{
    BY_HANDLE_FILE_INFORMATION info;
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 nt;
    DWORD got;
    if(!GetFileInformationByHandle(image,&info) || !info.nNumberOfLinks ||
       (!allow_links && info.nNumberOfLinks!=1) ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       !ReadFile(image,&dos,sizeof dos,&got,NULL) || got!=sizeof dos ||
       dos.e_magic!=IMAGE_DOS_SIGNATURE || dos.e_lfanew<(LONG)sizeof dos ||
       dos.e_lfanew>1024*1024 || SetFilePointer(image,dos.e_lfanew,NULL,FILE_BEGIN)==INVALID_SET_FILE_POINTER ||
       !ReadFile(image,&nt,sizeof nt,&got,NULL) || got!=sizeof nt) return FALSE;
    return nt.Signature==IMAGE_NT_SIGNATURE && nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 &&
        (nt.FileHeader.Characteristics&IMAGE_FILE_EXECUTABLE_IMAGE) &&
        !(nt.FileHeader.Characteristics&IMAGE_FILE_DLL) &&
        nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
        nt.OptionalHeader.Subsystem==subsystem;
}

static inline HANDLE nx_pin(const WCHAR *path,BOOL directory)
{
    DWORD flags=FILE_FLAG_OPEN_REPARSE_POINT|(directory?FILE_FLAG_BACKUP_SEMANTICS:0);
    HANDLE h=CreateFileW(path,directory?FILE_READ_ATTRIBUTES:GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,flags,NULL);
    if(h==INVALID_HANDLE_VALUE) return NULL;
    WCHAR actual[MAX_PATH+4];
    BY_HANDLE_FILE_INFORMATION info;
    DWORD n=GetFinalPathNameByHandleW(h,actual,ARRAYSIZE(actual),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    if(n>4 && n<ARRAYSIZE(actual) && !wcsncmp(actual,L"\\\\?\\",4) && !_wcsicmp(actual+4,path) &&
       GetFileInformationByHandle(h,&info) && !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) &&
       !!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==directory &&
       (directory || verified_pe(h,IMAGE_SUBSYSTEM_WINDOWS_CUI,FALSE))) return h;
    CloseHandle(h);
    return NULL;
}
