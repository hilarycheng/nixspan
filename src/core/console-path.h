#pragma once
#include "client-port.h"

/* The caller supplies a name from client_names, never a search path. */
static inline BOOL console_path(WCHAR path[MAX_PATH],const WCHAR *base,const WCHAR *name)
{
    if(!wcscmp(name,L"curl") || !wcscmp(name,L"ping") || !wcscmp(name,L"tar")){
        WCHAR system[MAX_PATH];
        UINT n=GetSystemDirectoryW(system,MAX_PATH);
        return n && n<MAX_PATH && swprintf_s(path,MAX_PATH,L"%ls\\%ls.exe",system,name)>0;
    }
    return swprintf_s(path,MAX_PATH,L"%ls\\ports\\%ls.exe",base,name)>0;
}
