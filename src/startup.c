#include <windows.h>
#include <unistd.h>
#include <intrin.h>
#include <stdint.h>
int main(void);
extern uintptr_t __security_cookie;

void __stdcall entry(void *arg)
{
    (void)arg;
    if(!__security_cookie || __security_cookie==0x00002B992DDFA232ULL)
        __fastfail(FAST_FAIL_GS_COOKIE_INIT);
    _exit(main());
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
