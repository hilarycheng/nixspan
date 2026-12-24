#pragma once
/* Freestanding Clang x64 target only. No host UCRT headers on this path. */
#include <stdint.h>
#define SCNuMAX "llu"
#define PRId32 __INT32_FMTd__
#define PRIu32 __UINT32_FMTu__
#define PRIx32 __UINT32_FMTx__
#define PRId64 __INT64_FMTd__
#define PRIu64 __UINT64_FMTu__
#define PRIx64 __UINT64_FMTx__
