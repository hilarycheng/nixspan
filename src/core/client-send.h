#pragma once
API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtDelayExecution(BOOLEAN,PLARGE_INTEGER);
NTSYSAPI ULONG NTAPI RtlGetCurrentDirectory_U(ULONG,PWSTR);

static int rt_send_client(ClientKey key,ClientRequest *request,ULONG bytes)
{
    UNICODE_STRING path;
    WCHAR name[80]=L"\\Device\\NamedPipe\\NixSpan-";
    client_suffix(name+ARRAYSIZE(L"\\Device\\NamedPipe\\NixSpan-")-1,&key);
    RtlInitUnicodeString(&path,name);
    SECURITY_QUALITY_OF_SERVICE security={sizeof security,SecurityIdentification,SECURITY_STATIC_TRACKING,FALSE};
    OBJECT_ATTRIBUTES oa={0};
    oa.Length=sizeof oa;
    oa.ObjectName=&path;
    oa.Attributes=OBJ_CASE_INSENSITIVE;
    oa.SecurityQualityOfService=&security;
    IO_STATUS_BLOCK io={0};
    HANDLE pipe;
    /* Two pipeline stages may reach a busy listener in the same quantum. */
    for(int i=0;;i++){
        NTSTATUS s=NtOpenFile(&pipe,FILE_READ_DATA|FILE_WRITE_DATA|SYNCHRONIZE,&oa,&io,0,
                              FILE_SYNCHRONOUS_IO_NONALERT|FILE_NON_DIRECTORY_FILE);
        if(!s) break;
        if(i==50 || ((ULONG)s!=0xc00000ac && (ULONG)s!=0xc00000ae)) return 126;
        LARGE_INTEGER delay={.QuadPart=-100000};
        if(NtDelayExecution(FALSE,&delay)) return 126;
    }
    BYTE proof[sizeof key.proof];
    unsigned diff=0;
    if(NtReadFile(pipe,NULL,NULL,NULL,&io,proof,sizeof proof,NULL,NULL) || io.Information!=sizeof proof){
        NtClose(pipe);
        return 126;
    }
    for(unsigned i=0;i<sizeof proof;i++) diff|=proof[i]^key.proof[i];
    if(diff){NtClose(pipe);return 126;}
    DWORD code=126;
    if(NtWriteFile(pipe,NULL,NULL,NULL,&io,request,bytes,NULL,NULL) || io.Information!=bytes ||
       NtReadFile(pipe,NULL,NULL,NULL,&io,&code,sizeof code,NULL,NULL) ||
       io.Information!=sizeof code || code>255) code=126;
    NtClose(pipe);
    return (int)code;
}
