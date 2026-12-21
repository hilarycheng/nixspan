#pragma once
#include <windows.h>
static inline long long life_now(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
static _Thread_local long long life_before_create,life_after_create;
