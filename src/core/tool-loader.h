#pragma once
#include "nt-process.h"

NTSYSAPI NTSTATUS NTAPI LdrLoadDll(PWSTR,PULONG,PUNICODE_STRING,PHANDLE);
NTSYSAPI NTSTATUS NTAPI LdrGetProcedureAddress(HANDLE,PANSI_STRING,ULONG,PVOID *);

typedef struct { UNICODE_STRING value; WCHAR text[MAX_PATH]; } NxImagePath;

static ULONG nx_image_path(NxImagePath *path)
{
    if(NtQueryInformationProcess((HANDLE)(LONG_PTR)-1,(PROCESSINFOCLASS)43,path,sizeof *path,NULL)<0 ||
       path->value.Buffer!=path->text || path->value.Length>=sizeof path->text ||
       path->value.Length%2) return 0;
    ULONG n=path->value.Length/2;
    path->text[n]=0;
    return n;
}

static int nx_invoke(const WCHAR *path,HANDLE section)
{
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,path);
    HANDLE module;
    if(LdrLoadDll(NULL,NULL,&name,&module)<0) return 126;
    ANSI_STRING symbol={10,11,"nx_tool_v1"};
    PVOID entrypoint=NULL;
    if(LdrGetProcedureAddress(module,&symbol,0,&entrypoint)<0 || !entrypoint) return 126;
    ((void (__stdcall *)(HANDLE))entrypoint)(section);
    return 125;
}
