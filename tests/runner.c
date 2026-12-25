#include <windows.h>
#include <winternl.h>
#include <bcrypt.h>
#include <sddl.h>
#include <winioctl.h>
#include <wchar.h>
#include "nt-launch.h"
#include "summary.h"
#include "phase-summary.h"
#include "memory-summary.h"
#include "handle-summary.h"
#include "schedule-summary.h"
#include "function-summary.h"

enum Mode { CHECK, BENCH, PHASES, PHASES_CSV, SUSPENDED, SUSPENDED_CSV,
            MEMORY, MEMORY_CSV, HANDLES, HANDLES_CSV, SCHEDULE, SCHEDULE_CSV, FUNCTIONS };

static BOOL identical(HANDLE a,HANDLE b)
{
    static BYTE left[16384],right[16384];
    for(;;){
        DWORD m,n;
        if(!ReadFile(a,left,sizeof left,&m,NULL) || !ReadFile(b,right,sizeof right,&n,NULL) ||
           m!=n || memcmp(left,right,m)) return FALSE;
        if(!m) return TRUE;
    }
}

static int run(const WCHAR *image,enum Mode mode,unsigned index)
{
    BOOL paired=mode==SUSPENDED || mode==SUSPENDED_CSV;
    BOOL memory=mode==MEMORY || mode==MEMORY_CSV;
    BOOL handles=mode==HANDLES || mode==HANDLES_CSV;
    unsigned schedule=mode==FUNCTIONS?2u:(unsigned)(mode==SCHEDULE || mode==SCHEDULE_CSV);
    BOOL csv=mode==PHASES_CSV || mode==SUSPENDED_CSV || mode==MEMORY_CSV ||
             mode==HANDLES_CSV || mode==SCHEDULE_CSV || mode==FUNCTIONS;
    if(handles && index>=HANDLE_LEVELS) return 2;
    if(memory && (index>=MEMORY_LEVELS || !memory_ready(index))){
        fprintf(stderr,"Memory test requires 4 KiB pages and space for both copies plus 512 MiB\n");
        return 113;
    }
    WCHAR path[MAX_PATH],root[MAX_PATH],env[768]={0},name[96];
    DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH);
    UINT len=GetSystemWindowsDirectoryW(root,MAX_PATH);
    if(!n || n>=MAX_PATH || !len || len>=MAX_PATH) return 100;
    WCHAR *leaf=wcsrchr(path,L'\\');
    if(!leaf || ++leaf-path>MAX_PATH-32 ||
       swprintf_s(leaf,MAX_PATH-(size_t)(leaf-path),L"native\\%ls",image)<0) return 101;
    HANDLE lock=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(lock==INVALID_HANDLE_VALUE) return 102;
    BY_HANDLE_FILE_INFORMATION file;
    HANDLE target=INVALID_HANDLE_VALUE;
    HANDLE job=CreateJobObjectW(NULL,NULL),section=NULL;
    PROCESS_INFORMATION pi={0};
    Report *report=NULL;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim={0};
    lim.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    lim.BasicLimitInformation.ActiveProcessLimit=8;
    BOOL owned=FALSE,joined=FALSE;
    int rc=103;
    if(!GetFileInformationByHandle(lock,&file) ||
       (file.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       !job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&lim,sizeof(lim))) goto done;
    if(mode==BENCH && (index==3 || index==4 || index==5)){
        WCHAR dir[MAX_PATH];
        ULONGLONG nonce[2];
        size_t prefix=(size_t)(leaf-path);
        if(BCryptGenRandom(NULL,(BYTE *)nonce,sizeof nonce,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
           swprintf_s(dir,MAX_PATH,L"%.*lsproc-%016llX%016llX",(int)prefix,path,nonce[0],nonce[1])<0 ||
           !CreateDirectoryW(dir,NULL) || !SetCurrentDirectoryW(dir) ||
           !CreateDirectoryW(L"bin",NULL) || !CopyFileW(path,L"bin\\target.exe",TRUE)) goto done;
        target=CreateFileW(L"bin\\target.exe",GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        BY_HANDLE_FILE_INFORMATION child;
        if(target==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(target,&child) ||
           child.nNumberOfLinks!=1 || child.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY) ||
           child.nFileSizeLow!=file.nFileSizeLow || child.nFileSizeHigh!=file.nFileSizeHigh ||
           !identical(lock,target)) goto done;
    }
    if(mode!=CHECK){
        DWORD bytes=mode==BENCH?sizeof(Report):sizeof(PhaseReport);
        ULONGLONG rnd[2];
        if(BCryptGenRandom(NULL,(BYTE *)rnd,sizeof(rnd),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
           swprintf_s(name,96,L"Local\\Renew%016llX%016llX",rnd[0],rnd[1])<0) goto done;
        section=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,bytes,name);
        if(!section || GetLastError()==ERROR_ALREADY_EXISTS) goto done;
        report=MapViewOfFile(section,FILE_MAP_READ|FILE_MAP_WRITE,0,0,bytes);
        WCHAR mapping[180];
        if(!report || !local_section_path(mapping,ARRAYSIZE(mapping),name) ||
           swprintf_s(env,768,L"SystemRoot=%ls%cTEST_REPORT=%ls",root,0,mapping)<0) goto done;
    } else if(swprintf_s(env,768,L"SystemRoot=%ls",root)<0) goto done;
    rc=104;
    const WCHAR *cmd=mode==BENCH && index==3?
        L"process-test.exe \"two words\" \"\" \"a\\\"b\" \"end\\\\\" \"\u6e2c\u8a66\"":NULL;
    if(!create_nt(&pi,path,env,cmd)) goto done;
    owned=owned_image(&pi,path);
    rc=105;
    if(!owned || !ordinary(pi.hProcess,FALSE) || !AssignProcessToJobObject(job,pi.hProcess)) goto done;
    joined=TRUE;
    BOOL inside=FALSE;
    if(!IsProcessInJob(pi.hProcess,job,&inside) || !inside) goto done;
    if(report){
        report->owner=GetCurrentProcessId();
        report->worker=pi.dwProcessId;
        if(mode!=BENCH) ((PhaseReport *)report)->paired=(unsigned)paired;
        if(memory) ((PhaseReport *)report)->memory_case=index+1;
        if(handles) ((PhaseReport *)report)->handle_case=index+1;
        if(schedule) ((PhaseReport *)report)->schedule=schedule;
    }
    DWORD code;
    rc=106;
    if(ResumeThread(pi.hThread)!=1 || WaitForSingleObject(pi.hProcess,memory?180000:60000)!=WAIT_OBJECT_0 ||
       !GetExitCodeProcess(pi.hProcess,&code)) goto done;
    if(code){
        fprintf(stderr,"%ls exit=0x%08lX\n",image,code);
        rc=107;
        goto done;
    }
    if(report){
        rc=108;
        unsigned expected=handles?HANDLE_SAMPLES:(memory?MEMORY_SAMPLES:SAMPLES);
        if(report->owner!=GetCurrentProcessId() || report->worker!=pi.dwProcessId ||
           report->complete!=expected) goto done;
        if(mode==BENCH) summarize(&report->data,(int)index);
        else {
            const PhaseReport *phases=(const PhaseReport *)report;
            if(phases->paired!=(unsigned)paired || phases->memory_case!=(memory?index+1:0) ||
               phases->handle_case!=(handles?index+1:0) || phases->schedule!=(unsigned)schedule) goto done;
            if(mode==FUNCTIONS) rc=function_results(phases);
            else if(schedule) rc=schedule_results(phases,csv);
            else if(handles) rc=handle_results(phases,index,csv);
            else if(memory) rc=memory_results(phases,index,csv);
            else rc=phase_results(phases,csv,0);
            if(!rc && paired) rc=phase_results(phases,csv,1);
            if(rc) goto done;
        }
    }
    fprintf(csv?stderr:stdout,"%ls PASS\n",image);
    rc=0;
done:
    if(rc) fprintf(stderr,"%ls step=%d error=%lu\n",image,rc,GetLastError());
    if(owned && !joined && WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT)
        TerminateProcess(pi.hProcess,125);
    if(job) CloseHandle(job);
    if(pi.hThread) CloseHandle(pi.hThread);
    if(pi.hProcess) CloseHandle(pi.hProcess);
    if(report) UnmapViewOfFile(report);
    if(section) CloseHandle(section);
    if(target!=INVALID_HANDLE_VALUE) CloseHandle(target);
    CloseHandle(lock);
    return rc;
}

static HANDLE denied_file=INVALID_HANDLE_VALUE;

static BOOL denied_fixture(void)
{
    /* Restrict only this disposable file. Attribute-only access can succeed
       through the parent directory. Deny the synchronous open used by lstat.
       Retain a private asynchronous handle for cleanup after the test. */
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,FALSE};
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(D;;0x00100080;;;OW)(A;;FA;;;OW)",SDDL_REVISION_1,&sa.lpSecurityDescriptor,NULL)) return FALSE;
    denied_file=CreateFileW(L"work\\denied",FILE_WRITE_DATA|DELETE,7,&sa,CREATE_NEW,FILE_FLAG_OVERLAPPED,NULL);
    LocalFree(sa.lpSecurityDescriptor);
    if(denied_file==INVALID_HANDLE_VALUE) return FALSE;
    HANDLE check=CreateFileW(L"work\\denied",FILE_READ_ATTRIBUTES|SYNCHRONIZE,7,NULL,
        OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(check==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_ACCESS_DENIED;
    CloseHandle(check);
    return FALSE;
}

static BOOL path_fixtures(const WCHAR *dir)
{
    if(!CreateDirectoryW(L"target",NULL)) return FALSE;
    HANDLE h=CreateFileW(L"target\\guard.bin",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE) return FALSE;
    DWORD bytes=0;
    BOOL ok=WriteFile(h,"safe",4,&bytes,NULL) && bytes==4;
    CloseHandle(h);
    if(!ok || !CopyFileW(L"target\\guard.bin",L"work\\system.ini",TRUE) ||
       !SetFileAttributesW(L"work\\system.ini",FILE_ATTRIBUTE_SYSTEM) ||
       !CreateHardLinkW(L"work\\alias.bin",L"target\\guard.bin",NULL) ||
       !CreateDirectoryW(L"work\\junction",NULL)) return FALSE;
    struct {
        DWORD tag;
        USHORT length,reserved,offset,size,print,printSize;
        WCHAR path[MAX_PATH+8];
    } point={0};
    int n=swprintf_s(point.path,MAX_PATH+8,L"\\??\\%ls\\target",dir);
    if(n<=0) return FALSE;
    point.tag=IO_REPARSE_TAG_MOUNT_POINT;
    point.size=(USHORT)(2*n);
    point.print=(USHORT)(point.size+2);
    point.length=(USHORT)(point.size+12);
    h=CreateFileW(L"work\\junction",GENERIC_WRITE,0,NULL,OPEN_EXISTING,
                  FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,NULL);
    if(h==INVALID_HANDLE_VALUE) return FALSE;
    ok=DeviceIoControl(h,FSCTL_SET_REPARSE_POINT,&point,8u+point.length,NULL,0,&bytes,NULL);
    CloseHandle(h);
    if(ok && !CreateSymbolicLinkW(L"work\\win-link",L"system.ini",SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)){
        DWORD reason=GetLastError();
        if(reason!=ERROR_PRIVILEGE_NOT_HELD && reason!=ERROR_ACCESS_DENIED) return FALSE;
        printf("SKIP Windows symlink creation (%lu), testing junction and MSYS links\n",reason);
        /* Only a confirmed denial allows the test to skip this fixture. */
        h=CreateFileW(L"work\\win-link.skip",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if(h==INVALID_HANDLE_VALUE) return FALSE;
        CloseHandle(h);
    }
    return ok;
}

/* Run the actual Fish binary from this build. The two restricted handles
   stay private to this process throughout the test. */
static int fish_listing(const WCHAR *home)
{
    WCHAR image[MAX_PATH],script[MAX_PATH],cmd[MAX_PATH*2+32],unix_home[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,image,MAX_PATH);
    if(!n || n>=MAX_PATH) return 118;
    WCHAR *leaf=wcsrchr(image,L'\\');
    if(!leaf) return 118;
    *leaf=0;
    if(swprintf_s(script,MAX_PATH,L"%ls\\..\\..\\tests\\ls-metadata.fish",image)<0 ||
       wcscat_s(image,MAX_PATH,L"\\fish.exe") ||
       swprintf_s(cmd,ARRAYSIZE(cmd),L"\"%ls\" -N -P \"%ls\"",image,script)<0 ||
       wcscpy_s(unix_home,MAX_PATH,home)) return 118;
    unix_home[1]=unix_home[0];
    unix_home[0]='/';
    for(WCHAR *p=unix_home;*p;p++) if(*p=='\\') *p='/';
    if(!SetEnvironmentVariableW(L"HOME",unix_home) || !SetEnvironmentVariableW(L"PATH",L"/bin"))
        return 118;
    HANDLE lock=CreateFileW(L"work\\locked",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_SYSTEM,NULL);
    if(lock==INVALID_HANDLE_VALUE) return 119;
    DWORD bytes,code=120;
    STARTUPINFOW si={0};
    PROCESS_INFORMATION pi={0};
    si.cb=sizeof si;
    if(WriteFile(lock,"plain system file",17,&bytes,NULL) && bytes==17 &&
       CreateProcessW(image,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)){
        if(WaitForSingleObject(pi.hProcess,30000)!=WAIT_OBJECT_0){
            TerminateProcess(pi.hProcess,125);
            WaitForSingleObject(pi.hProcess,3000);
        }else if(!GetExitCodeProcess(pi.hProcess,&code)) code=121;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(lock);
    if(!DeleteFileW(L"work\\locked")) return 122;
    printf("Fish ls metadata, ACL, sharing violation and missing operand: %lu\n",code);
    return (int)code;
}

int wmain(int argc,WCHAR **argv)
{
    BOOL functions=argc==2 && !wcscmp(argv[1],L"--functions-csv");
    BOOL schedule=argc==2 && (!wcscmp(argv[1],L"--schedule") || !wcscmp(argv[1],L"--schedule-csv"));
    BOOL handles=(argc==2 || argc==3) &&
        (!wcscmp(argv[1],L"--handles") || !wcscmp(argv[1],L"--handles-csv"));
    BOOL memory=(argc==2 || argc==3) &&
        (!wcscmp(argv[1],L"--memory") || !wcscmp(argv[1],L"--memory-csv"));
    BOOL libc=argc==2 && !wcscmp(argv[1],L"--libc-bench");
    BOOL io=argc==2 && !wcscmp(argv[1],L"--io-bench");
    BOOL fd=argc==2 && !wcscmp(argv[1],L"--fd-bench");
    BOOL process=argc==2 && !wcscmp(argv[1],L"--process-bench");
    BOOL listing=argc==2 && !wcscmp(argv[1],L"--fish-ls");
    BOOL fs=listing || (argc==2 && !wcscmp(argv[1],L"--fs-bench"));
    BOOL alloc=argc==2 && !wcscmp(argv[1],L"--alloc-bench");
    BOOL bench=argc==2 && !wcscmp(argv[1],L"--bench");
    BOOL phases=argc==2 && !wcscmp(argv[1],L"--phases");
    BOOL suspended=argc==2 && (!wcscmp(argv[1],L"--suspended") || !wcscmp(argv[1],L"--suspended-csv"));
    BOOL csv=argc==2 && (!wcscmp(argv[1],L"--phases-csv") || !wcscmp(argv[1],L"--suspended-csv"));
    if(memory) csv=!wcscmp(argv[1],L"--memory-csv");
    if(handles) csv=!wcscmp(argv[1],L"--handles-csv");
    if(schedule) csv=!wcscmp(argv[1],L"--schedule-csv");
    if(functions) csv=TRUE;
    if(argc!=1 && !libc && !io && !fd && !process && !fs && !alloc && !bench && !phases && !csv && !suspended && !memory && !handles && !schedule) return 2;
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) || !ordinary(GetCurrentProcess(),TRUE)) return 3;
    fprintf(csv?stderr:stdout,"Windows Native RID=%lu\n",identity.level);
    if(libc) return run(L"libc-test.exe",BENCH,5);
    if(io) return run(L"io-bench.exe",BENCH,6);
    if(fd) return run(L"fd-test.exe",BENCH,4);
    if(process) return run(L"process-test.exe",BENCH,3);
    if(fs){
        WCHAR dir[MAX_PATH];
        ULONGLONG random[2];
        DWORD n=GetModuleFileNameW(NULL,dir,MAX_PATH);
        if(!n || n>=MAX_PATH) return 114;
        WCHAR *leaf=wcsrchr(dir,L'\\');
        if(!leaf || BCryptGenRandom(NULL,(BYTE *)random,sizeof random,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
           swprintf_s(leaf,MAX_PATH-(size_t)(leaf-dir),L"\\fs-%016llX%016llX",random[0],random[1])<0 ||
           !CreateDirectoryW(dir,NULL) || !SetCurrentDirectoryW(dir) || !CreateDirectoryW(L"work",NULL)) return 115;
        if(!listing && !path_fixtures(dir)) return 116;
        /* Repeat the cwd spelling used by Fish after cd /c/... */
        if(dir[0]>=L'A' && dir[0]<=L'Z') dir[0]=(WCHAR)(dir[0]-L'A'+L'a');
        if(!SetCurrentDirectoryW(dir)) return 115;
        int rc=116;
        if(denied_fixture()) rc=listing?fish_listing(dir):run(L"fs-test.exe",BENCH,2);
        if(denied_file!=INVALID_HANDLE_VALUE){
            FILE_DISPOSITION_INFO disposition={TRUE};
            if(!SetFileInformationByHandle(denied_file,FileDispositionInfo,&disposition,sizeof disposition))
                rc=117;
            CloseHandle(denied_file);
        }
        return rc;
    }
    if(functions) return run(L"phases.exe",FUNCTIONS,0);
    if(schedule) return run(L"phases.exe",csv?SCHEDULE_CSV:SCHEDULE,0);
    if(memory || handles){
        const unsigned *levels=handles?handle_counts:memory_mib;
        unsigned start=0,end=handles?HANDLE_LEVELS:MEMORY_LEVELS;
        enum Mode mode=handles?(csv?HANDLES_CSV:HANDLES):(csv?MEMORY_CSV:MEMORY);
        if(argc==3){
            WCHAR size[16];
            for(;start<end;++start){
                swprintf_s(size,16,L"%u",levels[start]);
                if(!wcscmp(argv[2],size)) break;
            }
            if(start==end) return 2;
            end=start+1;
        }
        if(csv && handles) handle_header();
        if(csv && memory) puts("mib,pages,mode,sample,clone_ns,child_ready_ns,wait_before_child_ns,first_write_ns,repeat_write_ns,total_ns");
        for(unsigned i=start;i<end;++i){
            int rc=run(L"phases.exe",mode,i);
            if(rc) return rc;
        }
        return 0;
    }
    if(suspended) return run(L"phases.exe",csv?SUSPENDED_CSV:SUSPENDED,0);
    if(phases || csv) return run(L"phases.exe",csv?PHASES_CSV:PHASES,0);
    int rc=run(L"fork.exe",CHECK,0);
    if(!rc) rc=run(L"check.exe",CHECK,0);
    if(!rc) rc=run(L"alloc.exe",CHECK,0);
    if(!rc && alloc) rc=run(L"alloc-bench.exe",BENCH,1);
    if(!rc && bench) rc=run(L"bench.exe",BENCH,0);
    return rc;
}
