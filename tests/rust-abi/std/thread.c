/* Check the OS name independently of Rust's cached thread name. */
#include "core/nt-process.h"
#include <string.h>

int check_thread_name(void)
{
    struct { UNICODE_STRING name; WCHAR text[64]; } data;
    static const WCHAR expected[]=L"nx-std-test";
    if(NtQueryInformationThread((HANDLE)(LONG_PTR)-2,(THREADINFOCLASS)38,&data,
                                sizeof data,NULL)<0) return 0;
    return data.name.Length==sizeof expected-sizeof(WCHAR) &&
           data.name.Buffer && !memcmp(data.name.Buffer,expected,data.name.Length);
}
