#include <wchar.h>
#include <windows.h>

int nx_command(int argc,const char *const argv[],char out[32])
{
    (void)argc;
    (void)argv;
    (void)out;
    WCHAR cwd[MAX_PATH],tz[12];
    DWORD n=GetCurrentDirectoryW(MAX_PATH,cwd);
    if(!n || n>=MAX_PATH || !wcsrchr(cwd,L'\\') || wcscmp(wcsrchr(cwd,L'\\'),L"\\home") ||
       GetEnvironmentVariableW(L"TZ",tz,ARRAYSIZE(tz))!=4 || wcscmp(tz,L"UTC0")) return 125;
    Sleep(5000);
    return 1;
}
