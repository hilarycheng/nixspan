#include <windows.h>
#include <winternl.h>
#include <stdint.h>
#include <intrin.h>
extern uintptr_t __security_cookie;
__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);

void __stdcall entry(void *arg)
{
    (void)arg;
    if(!__security_cookie || __security_cookie==0x00002B992DDFA232ULL)
        __fastfail(FAST_FAIL_GS_COOKIE_INIT);
    RtlExitUserProcess(0);
}
