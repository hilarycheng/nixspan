/* Native /bin adapter. No Win32 image paths, PIDs or environment overrides
   cross this boundary. The server binds the actual adapter image to a tool. */
#include "internal.h"
#include "client-port.h"

API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtDelayExecution(BOOLEAN,PLARGE_INTEGER);
NTSYSAPI ULONG NTAPI RtlGetCurrentDirectory_U(ULONG,PWSTR);
int rt_pack(char *const [],char *const [],UNICODE_STRING *,WCHAR **);
#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

int main(int argc,char **argv)
{
    static ClientRequest request;
    ClientKey key;
    if(!argc || rt_client_streams(&key,&request)) return 126;
    ULONG n=RtlGetCurrentDirectory_U(sizeof request.cwd,request.cwd);
    if(n<6 || (n&1) || n>=sizeof request.cwd) return 126;
    request.cwd[n/2]=0;
    UNICODE_STRING line,path;
    WCHAR *env;
    char *empty[]={NULL};
#ifdef NX_NAME
    argv[0]=NX_NAME;
#else
    argv[0]=STRINGIFY(NS_CLIENT);
#endif
    if(rt_pack(argv,empty,&line,&env) || line.Length>=sizeof request.line) return 126;
    for(unsigned i=0;i<=line.Length/2;i++) request.line[i]=line.Buffer[i];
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
    ULONG bytes=offsetof(ClientRequest,line)+line.Length+sizeof(WCHAR);
    if(NtWriteFile(pipe,NULL,NULL,NULL,&io,&request,bytes,NULL,NULL) || io.Information!=bytes ||
       NtReadFile(pipe,NULL,NULL,NULL,&io,&code,sizeof code,NULL,NULL) ||
       io.Information!=sizeof code || code>255) code=126;
    NtClose(pipe);
    return (int)code;
}
