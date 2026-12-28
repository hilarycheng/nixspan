/* Exercise the same length and mount checks as the Win32 launcher. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "core/warm.h"

#define CHECK(x) do { if(!(x)){fprintf(stderr,"cwd check failed at %d\n",__LINE__);return 1;} } while(0)

int main(void)
{
    static const NsMounts mounts={1,{{L"/work",L"C:\\src"}}};
    CHECK(ns_drive_cwd(L"D:\\") && ns_drive_cwd(L"D:\\\u9999\u6e2f repo"));
    CHECK(ns_valid_cwd(L"C:\\src\\sub",&mounts));
    CHECK(!ns_valid_cwd(L"C:\\src2",&mounts) && !ns_valid_cwd(L"D:\\",&mounts));
    CHECK(!ns_drive_cwd(L"\\\\server\\dir") && !ns_drive_cwd(L"C:relative"));
    CHECK(!ns_drive_cwd(L"C:\\a\\..\\b") && !ns_drive_cwd(L"C:\\a\\\\b"));
    CHECK(!ns_drive_cwd(L"C:\\bad:name") && !ns_drive_cwd(L"C:\\trailing "));
    WCHAR path[NS_BASE+1]=L"C:\\a\\";
    wmemset(path+5,L'x',NS_BASE-5);
    CHECK(!ns_drive_cwd(path));
    path[NS_BASE-1]=0;
    CHECK(ns_drive_cwd(path));
    path[NS_BASE-2]=0xd800;
    CHECK(!ns_drive_cwd(path));
    puts("PASS drive roots, mount boundaries, long and invalid cwd");
    return 0;
}
