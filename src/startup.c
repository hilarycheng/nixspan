#include <windows.h>
#include <unistd.h>
#include <intrin.h>
#include <stdint.h>
#ifdef NX_LIFE_TRACE
#include "lifecycle/child.h"
#define ENTRY_MARK(i) (life_ticks[i]=life_counter())
#else
#define ENTRY_MARK(i) ((void)0)
#endif
int main(int,char **);
int rt_arguments(char ***);
int rt_import_fds(void);
int rt_env_init(void);
extern uintptr_t __security_cookie;

void __stdcall entry(void *arg)
{
    (void)arg;
    if(!__security_cookie || __security_cookie==0x00002B992DDFA232ULL)
        __fastfail(FAST_FAIL_GS_COOKIE_INIT);
    ENTRY_MARK(0);
    if(rt_import_fds()) _exit(122);
    ENTRY_MARK(1);
    if(rt_env_init()) _exit(120);
    ENTRY_MARK(2);
    char **argv;
    int argc=rt_arguments(&argv);
    if(argc<0) _exit(121);
    ENTRY_MARK(3);
    exit(main(argc,argv));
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
