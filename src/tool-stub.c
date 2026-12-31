#include "core/tool-loader.h"
#include "core/tool.h"
#include <stdint.h>
#include <intrin.h>

__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);
extern uintptr_t __security_cookie;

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
    return nx_invoke_pair(&path,end);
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
