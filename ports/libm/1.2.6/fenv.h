#pragma once
#include "fenv-bits.h"

/* Only the SSE floating-point unit is used by our x64 double ABI. */
static inline int fegetround(void)
{
    return (__builtin_ia32_stmxcsr() >> 3) & FE_TOWARDZERO;
}
static inline int fesetround(int mode)
{
    if(mode & ~FE_TOWARDZERO) return -1;
    unsigned csr=__builtin_ia32_stmxcsr();
    __builtin_ia32_ldmxcsr((csr & ~(FE_TOWARDZERO << 3)) | ((unsigned)mode << 3));
    return 0;
}
static inline int fetestexcept(int flags)
{
    return __builtin_ia32_stmxcsr() & flags & FE_ALL_EXCEPT;
}
static inline int feclearexcept(int flags)
{
    __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() & ~(flags & FE_ALL_EXCEPT));
    return 0;
}
static inline int feraiseexcept(int flags)
{
    __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() | (flags & FE_ALL_EXCEPT));
    return 0;
}
