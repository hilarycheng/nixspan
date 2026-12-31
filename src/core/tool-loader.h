#pragma once
#include "tool-pair.h"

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

static HANDLE nx_pin_module(const WCHAR *path)
{
    UNICODE_STRING name;
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&name,NULL,NULL)<0) return NULL;
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&name,
                          .Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE};
    IO_STATUS_BLOCK io;
    HANDLE file;
    NTSTATUS status=NtOpenFile(&file,FILE_READ_DATA|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&oa,&io,
                               FILE_SHARE_READ,FILE_NON_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&name);
    return status<0?NULL:file;
}

static int nx_invoke_pair(NxImagePath *path,ULONG end)
{
    HANDLE exe=nx_pin_module(path->text);
    if(!exe) return 126;
    for(ULONG i=0;i<8;i++) path->text[end+i]=L".nx.dll"[i];
    HANDLE dll=nx_pin_module(path->text);
    if(!dll || !nx_valid_pair(exe,dll)) return 126;
    /* Lock files until exit. Standalone launches keep the original arguments and descriptors. */
    return nx_invoke(path->text,NULL);
}
