#include <windows.h>
#include <winternl.h>
#include <stdlib.h>
#include "core/warm.h"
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
int rt_arguments(char ***,const WCHAR *,ULONG);
int rt_import_fds(NsBinding **);
int rt_env_init(const WCHAR *);
extern uintptr_t __security_cookie;

static void start(HANDLE section)
{
    if(!__security_cookie || __security_cookie==0x00002B992DDFA232ULL)
        __fastfail(FAST_FAIL_GS_COOKIE_INIT);
    ENTRY_MARK(0);
    NsBinding *binding=NULL;
    if(rt_import_fds(&binding)) _exit(122);
    if(section && NtClose(section)<0) _exit(122);
    ENTRY_MARK(1);
    if(rt_env_init(binding?binding->text+binding->args:NULL)) _exit(120);
    ENTRY_MARK(2);
    char **argv;
    int argc=rt_arguments(&argv,binding?binding->text:NULL,binding?binding->argc:0);
    if(binding){
        SecureZeroMemory(binding,offsetof(NsBinding,text)+(binding->args+binding->env)*sizeof(WCHAR));
        free(binding);
    }
    if(argc<0) _exit(121);
    ENTRY_MARK(3);
    exit(main(argc,argv));
}

void __stdcall entry(void *arg)
{
    (void)arg;
    start(NULL);
}

void __stdcall nx_tool_v1(HANDLE section)
{
    start(section);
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
