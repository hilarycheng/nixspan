#pragma once
#include "core/nt-client.h"
#include "output.h"
static LaunchUser identity;
static BOOL ordinary(HANDLE proc,BOOL parent)
{
    return ordinary_user(&identity,proc,parent);
}
static BOOL create_nt(PROCESS_INFORMATION *pi,const WCHAR *path,WCHAR *environment,const WCHAR *command)
{
    NTSTATUS status=start_native(pi,path,environment,command,NULL);
    if(status>=0) return TRUE;
    print_utf8(stderr,"Native launch failed NTSTATUS 0x%08lX\n",(ULONG)status);
    return FALSE;
}
