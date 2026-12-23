#include "core/tool-loader.h"
#include "core/tool-pair.h"
#include "core/tool.h"
#include <stdint.h>
#include <intrin.h>

__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);
extern uintptr_t __security_cookie;

static HANDLE pin(const WCHAR *path)
{
    UNICODE_STRING name;
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&name,NULL,NULL)<0) return NULL;
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&name,
                          .Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE};
    IO_STATUS_BLOCK io;
    HANDLE file;
    NTSTATUS status=NtOpenFile(&file,FILE_READ_DATA|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
                               FILE_SHARE_READ,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&name);
    return status<0?NULL:file;
}

static int dispatch(void)
{
    NxImagePath path;
    ULONG n=nx_image_path(&path);
    if(n<8 || n+4>MAX_PATH || path.text[1]!=':' || path.text[2]!='\\') return 126;
    ULONG end=n-4,base=end;
    if(path.text[end]!='.' || (path.text[end+1]|32)!='e' ||
       (path.text[end+2]|32)!='x' || (path.text[end+3]|32)!='e') return 126;
    while(base && path.text[base-1]!='\\') base--;
    if(base<3 || base==end || end-base>64) return 126;
    for(ULONG i=base;i<end;i++) if(!nx_tool_char(path.text[i])) return 126;
    HANDLE exe=pin(path.text);
    if(!exe) return 126;
    for(ULONG i=0;i<8;i++) path.text[end+i]=L".nx.dll"[i];
    HANDLE dll=pin(path.text);
    if(!dll || !nx_valid_pair(exe,dll)) return 126;
    /* Lock files until exit. Standalone launches keep the original arguments and descriptors. */
    return nx_invoke(path.text,NULL);
}

void __stdcall entry(void *unused)
{
    (void)unused;
    if(!__security_cookie || __security_cookie==0x00002B992DDFA232ULL)
        __fastfail(FAST_FAIL_GS_COOKIE_INIT);
    RtlExitUserProcess(dispatch());
}

__declspec(noreturn) void __cdecl __report_gsfailure(uintptr_t cookie)
{
    (void)cookie;
    __fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE);
}

__declspec(noreturn) void __cdecl __report_rangecheckfailure(void)
{
    __fastfail(FAST_FAIL_RANGE_CHECK_FAILURE);
}
