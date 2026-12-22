#pragma once
#include "nt-process.h"
NTSYSAPI NTSTATUS NTAPI NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);

static int ns_exe_suffix(const WCHAR *name,ULONG length)
{
    if(length<4) return 0;
    const WCHAR *p=name+length-4;
    return p[0]=='.' && (p[1]|32)=='e' && (p[2]|32)=='x' && (p[3]|32)=='e';
}

static __declspec(noinline) int ns_handle_exe(HANDLE file)
{
    struct { ULONG length; WCHAR name[4096]; } info;
    IO_STATUS_BLOCK io;
    if(NtQueryInformationFile(file,&io,&info,sizeof info,(FILE_INFORMATION_CLASS)9)!=0 ||
       info.length>sizeof info.name || (info.length&1)) return 0;
    return ns_exe_suffix(info.name,info.length/2);
}

/* Owner permissions for display. Each operation checks actual access. */
static unsigned ns_file_mode(HANDLE file,DWORD attrs,const UNICODE_STRING *resolved)
{
    if(attrs&FILE_ATTRIBUTE_DIRECTORY) return 0700;
    unsigned mode=attrs&FILE_ATTRIBUTE_READONLY?0400:0600;
    if(attrs&FILE_ATTRIBUTE_REPARSE_POINT) return mode;
    if(resolved){
        /* The short name may have a different extension. */
        ULONG n=resolved->Length/2;
        for(ULONG i=n;i && resolved->Buffer[i-1]!='\\';i--)
            if(resolved->Buffer[i-1]=='~') return mode|(ns_handle_exe(file)?0100:0);
        return mode|(ns_exe_suffix(resolved->Buffer,n)?0100:0);
    }
    return mode|(ns_handle_exe(file)?0100:0);
}
