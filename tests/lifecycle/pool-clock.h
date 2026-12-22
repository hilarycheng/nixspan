#pragma once

typedef struct {
    long long entry,ready,wake,bound,env,args,end,returned,leaving;
} ChildClock;

#ifdef NX_POOL_HOST
#include "host.h"

typedef struct {
    long long queued,start,image,token,create,created,resume,ready;
} BirthClock;

typedef struct {
    long long kernel,user;
} CpuClock;

static CpuClock cpu_clock(HANDLE process)
{
    FILETIME start,exit,kernel,user;
    if(!GetProcessTimes(process,&start,&exit,&kernel,&user)) ExitProcess(125);
    return (CpuClock){(long long)kernel.dwHighDateTime*4294967296LL+kernel.dwLowDateTime,
                      (long long)user.dwHighDateTime*4294967296LL+user.dwLowDateTime};
}

typedef struct {
    CpuClock startup,final;
    long long primary;
    BirthClock born;
    long long wait,ipc[7],bind,dispatch,exited,closed;
    long long bind_start,close_start;
} RunClock;

static RunClock active;
static int serialize_generic;
static DWORD exit_mode;
static SRWLOCK start_lock=SRWLOCK_INIT;
#endif
