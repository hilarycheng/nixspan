#pragma once
#include <windows.h>
#include <winternl.h>
#include <unistd.h>
NTSYSAPI NTSTATUS NTAPI RtlQueryEnvironmentVariable_U(PVOID,PUNICODE_STRING,PUNICODE_STRING);
NTSYSAPI NTSTATUS NTAPI NtOpenSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
NTSYSAPI NTSTATUS NTAPI NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
static void *open_session(const WCHAR *name,SIZE_T minimum)
{
    PVOID view=NULL;
    static WCHAR w[180];
    static UNICODE_STRING key,val;
    static HANDLE section;
    static SIZE_T size;
    static OBJECT_ATTRIBUTES oa;
    RtlInitUnicodeString(&key,name);
    val.Buffer=w;val.MaximumLength=sizeof(w);
    if(RtlQueryEnvironmentVariable_U(NULL,&key,&val)<0) _exit(121);
    oa.Length=sizeof(oa);oa.Attributes=OBJ_CASE_INSENSITIVE;oa.ObjectName=&val;
    if(NtOpenSection(&section,SECTION_MAP_READ|SECTION_MAP_WRITE,&oa)<0) _exit(122);
    if(NtMapViewOfSection(section,(HANDLE)(LONG_PTR)-1,&view,0,0,NULL,&size,1,0,PAGE_READWRITE)<0 ||
       size<minimum) _exit(123);
    NtClose(section);
    return view;
}
