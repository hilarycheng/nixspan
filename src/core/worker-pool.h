#pragma once
#include <windows.h>
#include "session-daemon.h"
#include "warm.h"

typedef struct NxPool NxPool;
typedef enum { NX_HIT=1, NX_REFILL, NX_COLD } NxSource;

NxPool *nx_pool_open(const NsMounts *,unsigned);
NxPool *nx_pool_open_parallel(const NsMounts *,unsigned);
void nx_pool_close(NxPool *);
BOOL nx_pool_fill(NxPool *);
DWORD nx_pool_run(NxPool *,NxCommand,const WCHAR *const [],const WCHAR *const [],const WCHAR *,
                  const NsFd *,size_t,HANDLE,DWORD,NxSource *);
