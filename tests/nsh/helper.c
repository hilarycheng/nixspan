#ifdef NATIVE
#include <windows.h>
#include <winternl.h>
__declspec(dllimport) __declspec(noreturn) void NTAPI RtlExitUserProcess(NTSTATUS);
NTSYSAPI NTSTATUS NTAPI NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
NTSYSAPI NTSTATUS NTAPI NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
void NTAPI entry(void *arg)
{
    (void)arg;
#if OP>=2
    static IO_STATUS_BLOCK io;
    static BYTE b;
    UNICODE_STRING line=NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters->CommandLine;
    if(line.Length!=32) RtlExitUserProcess(121);
    ULONG_PTR value=0;
    for(int i=0;i<16;++i) {
        WCHAR c=line.Buffer[i];
        if(!((c>=48 && c<=57)||(c>=97 && c<=102))) RtlExitUserProcess(121);
        value=value*16+(c>=97?c-87:c-48);
    }
    HANDLE h=(HANDLE)value;
    b=OP==2?97:0;
    NTSTATUS s=OP==2 ? NtWriteFile(h,NULL,NULL,NULL,&io,&b,1,NULL,NULL) :
                      NtReadFile(h,NULL,NULL,NULL,&io,&b,1,NULL,NULL);
    if(s!=0 || io.Information!=1 || b!=97) RtlExitUserProcess(122);
#endif
    RtlExitUserProcess(0);
}
#else
#include <unistd.h>
int main(void)
{
#if OP==2
    return write(1,"a",1)==1?0:122;
#elif OP==3
    char b=0;
    return read(0,&b,1)==1 && b=='a'?0:122;
#else
    return 0;
#endif
}
#endif
