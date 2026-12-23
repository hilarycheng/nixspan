#pragma once
#include "client-port.h"

/* The caller supplies a name from client_names, never a search path. */
static inline BOOL console_path(WCHAR path[MAX_PATH],const WCHAR *base,const WCHAR *name)
{
    BOOL system_tool=!wcscmp(name,L"ping") || !wcscmp(name,L"tar");
#ifndef NX_POOL_CLIENT
    /* The standalone Bash test package has no downloads port. */
    system_tool=system_tool || !wcscmp(name,L"curl");
#endif
    if(system_tool){
        WCHAR system[MAX_PATH];
        UINT n=GetSystemDirectoryW(system,MAX_PATH);
        return n && n<MAX_PATH && swprintf_s(path,MAX_PATH,L"%ls\\%ls.exe",system,name)>0;
    }
    return swprintf_s(path,MAX_PATH,L"%ls\\ports\\%ls.exe",base,name)>0;
}
