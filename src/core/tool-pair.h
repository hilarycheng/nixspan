#pragma once
#include "nt-process.h"

NTSYSAPI NTSTATUS NTAPI NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);
NTSYSAPI NTSTATUS NTAPI NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);

static BOOL nx_read_at(HANDLE file,LONGLONG offset,void *data,ULONG size)
{
    IO_STATUS_BLOCK io;
    LARGE_INTEGER at={.QuadPart=offset};
    return !NtReadFile(file,NULL,NULL,NULL,&io,data,size,&at,NULL) && io.Information==size;
}

/* Verify full digests when pairing. Compare trailer tags at launch while both files are locked. */
static BOOL nx_read_tag(HANDLE file,BYTE tag[40])
{
    struct {
        LARGE_INTEGER allocation,size;
        ULONG links;
        BOOLEAN deleting,directory;
    } info;
    IO_STATUS_BLOCK io;
    return !NtQueryInformationFile(file,&io,&info,sizeof info,(FILE_INFORMATION_CLASS)5) &&
           io.Information==sizeof info && info.links==1 && !info.directory && !info.deleting &&
           info.size.QuadPart>40 && info.size.QuadPart<=64*1024*1024 &&
           nx_read_at(file,info.size.QuadPart-40,tag,40);
}

static BOOL nx_valid_pair(HANDLE exe,HANDLE dll)
{
    IMAGE_DOS_HEADER mz;
    IMAGE_NT_HEADERS64 pe;
    BYTE tag[40],pair[40];
    if(!nx_read_at(dll,0,&mz,sizeof mz) || mz.e_magic!=IMAGE_DOS_SIGNATURE ||
       mz.e_lfanew<(LONG)sizeof mz || mz.e_lfanew>1024*1024 ||
       !nx_read_at(dll,mz.e_lfanew,&pe,sizeof pe) || pe.Signature!=IMAGE_NT_SIGNATURE ||
       pe.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       !(pe.FileHeader.Characteristics&IMAGE_FILE_DLL) ||
       pe.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
       pe.OptionalHeader.Subsystem!=IMAGE_SUBSYSTEM_NATIVE || pe.OptionalHeader.AddressOfEntryPoint ||
       !nx_read_tag(exe,tag) || !nx_read_tag(dll,pair)) return FALSE;
    for(unsigned i=0;i<8;i++) if(tag[i]!="NXTOOL02"[i]) return FALSE;
    for(unsigned i=0;i<sizeof tag;i++) if(tag[i]!=pair[i]) return FALSE;
    return TRUE;
}
