#pragma once
#include <windows.h>
__declspec(dllimport) long __stdcall NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);
extern long long life_ticks[10];
static inline long long life_counter(void)
{
    LARGE_INTEGER t;
    return NtQueryPerformanceCounter(&t,NULL)==0?t.QuadPart:0;
}
void life_finish(void);
