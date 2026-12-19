/* A valid PE in a private directory must not qualify as a serviced client.
   Keep all children suspended. Only test images from this build are used. */
#include <windows.h>
#include <stdio.h>
#include "win32-launch.h"

/* This harness has no running child. A foreground request is a test failure. */
int ns_foreground(int pid)
{
    fprintf(stderr,"Unexpected foreground request for PID %d\n",pid);
    ExitProcess(5);
}

static BOOL accepted(const WCHAR *name,HANDLE stream)
{
    WCHAR path[MAX_PATH],line[]=L"check",env[2]={0};
    DWORD n=GetFullPathNameW(name,MAX_PATH,path,NULL);
    if(!n || n>=MAX_PATH) ExitProcess(2);
    const ULONG kind[]={NS_READ_FILE,NS_WRITE_FILE,NS_WRITE_FILE};
    const HANDLE handles[]={stream,stream,stream};
    int pid=0;
    Launch *child=ns_prepare_windows(path,1,line,env,kind,handles,&pid);
    if(!child) return FALSE;
    ns_release(child);
    return TRUE;
}

int main(void)
{
    HANDLE stream=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                              NULL,OPEN_EXISTING,0,NULL);
    if(stream==INVALID_HANDLE_VALUE) return 3;
    BOOL ok=CopyFileW(L"check.exe",L"control.exe",TRUE) &&
        accepted(L"control.exe",stream) &&
        CopyFileW(L"control.exe",L"curl.exe",TRUE) && !accepted(L"curl.exe",stream) &&
        CopyFileW(L"control.exe",L"SSH.EXE",TRUE) && !accepted(L"SSH.EXE",stream) &&
        CreateHardLinkW(L"alias.exe",L"control.exe",NULL) && !accepted(L"control.exe",stream);
    CloseHandle(stream);
    if(!ok) return 4;
    puts("PASS local console control, misplaced curl and SSH, ordinary hard link rejection");
    return 0;
}
