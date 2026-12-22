#pragma once
#include "session-daemon.h"
#include "warm.h"
#include <wchar.h>

enum { NX_WORKER_MAGIC=0x3257584e };

typedef struct {
    DWORD magic,command;
    HANDLE output;
    NsBinding binding;
#if defined(NX_POOL_HOST) || defined(NX_POOL_CHILD)
    DWORD exit_mode;
#endif
} NxDispatch;

static inline int nx_args(NxCommand cmd,const NsBinding *b)
{
    if(!ns_valid_vectors(b)) return 0;
    if(cmd==NX_TRUE) return b->argc==1 && !wcscmp(b->text,L"true");
    return cmd==NX_DATE && b->argc==3 && !wcscmp(b->text,L"date") &&
           !wcscmp(b->text+5,L"-u") && !wcscmp(b->text+8,L"+%s");
}
