#pragma once
#include <windows.h>
static inline long long life_now(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
static _Thread_local long long life_before_create,life_after_create;
#ifdef NX_PROMPT_TIMING
typedef struct {
    long long query,hit,begin,wait,ready,bound,mounted,queued,resumed;
} PromptTimes;
#endif
