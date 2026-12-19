#pragma once
#include_next <stdint.h>

/* Clang's Windows target keeps a 16-bit __WINT_TYPE__ with -fno-short-wchar.
   The cross SDK exposes a 32-bit wint_t for Unicode scalar values and WEOF. */
#undef WINT_MIN
#undef WINT_MAX
#define WINT_MIN 0U
#define WINT_MAX UINT32_MAX
