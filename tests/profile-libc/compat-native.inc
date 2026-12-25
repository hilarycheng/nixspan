#include "core/shebang.h"
static int ea_write(HANDLE h,int bit)
{
    _Alignas(4) BYTE ea[22]={0,0,0,0,0,12,1,0};
    memcpy(ea+8,"NIXSPAN.MODE",13);
    if(bit==EA_ABSENT) ea[6]=0;
    else ea[21]=(BYTE)bit;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtSetEaFile(h,&io,ea,bit==EA_ABSENT?21:22);
    return s?error(s):0;
}

/* Never move an existing fd's file position. A separate open references
   the same object even after a rename. Fail closed on unreadable headers. */
static int legacy_header(HANDLE h,int direct)
{
    HANDLE reader=h;
    IO_STATUS_BLOCK io;
    if(!direct){
        UNICODE_STRING empty={0};
        OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.RootDirectory=h,.ObjectName=&empty};
        if(NtOpenFile(&reader,FILE_READ_DATA|FILE_EXECUTE|SYNCHRONIZE,&oa,&io,
                      7,FILE_SYNCHRONOUS_IO_NONALERT)!=0) return -1;
    }
    char data[256];
    LARGE_INTEGER zero={0};
    int result=-1;
    NTSTATUS s=NtReadFile(reader,NULL,NULL,NULL,&io,data,3,&zero,NULL);
    if((ULONG)s==0xc0000011) result=0;
    else if(!s){
        if(io.Information<3 || data[0]!='#' || data[1]!='!') result=0;
        else if(!NtReadFile(reader,NULL,NULL,NULL,&io,data,sizeof data,&zero,NULL))
            result=ns_shebang(data,io.Information);
    }
    if(!direct) NtClose(reader);
    return result;
}

static int compatible_mode(HANDLE h,int direct,LONGLONG size)
{
    int bit=ea_mode(h);
    if(bit!=EA_ABSENT) return bit;
    return size>=3 && legacy_header(h,direct)>0;
}
