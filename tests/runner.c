#include <windows.h>
#include <winternl.h>
#include <bcrypt.h>
#include <wchar.h>
#include "nt-launch.h"
#include "summary.h"
#include "phase-summary.h"

enum Mode { CHECK, BENCH, PHASES, PHASES_CSV, SUSPENDED, SUSPENDED_CSV };

static int run(const WCHAR *image,enum Mode mode)
{
    BOOL paired=mode==SUSPENDED || mode==SUSPENDED_CSV;
    BOOL csv=mode==PHASES_CSV || mode==SUSPENDED_CSV;
    WCHAR path[MAX_PATH],root[MAX_PATH],env[768]={0},name[96];
    DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH),session;
    UINT len=GetSystemWindowsDirectoryW(root,MAX_PATH);
    if(!n || n>=MAX_PATH || !len || len>=MAX_PATH ||
       !ProcessIdToSessionId(GetCurrentProcessId(),&session) || !session) return 100;
    WCHAR *leaf=wcsrchr(path,L'\\');
    if(!leaf || ++leaf-path>MAX_PATH-32 ||
       swprintf_s(leaf,MAX_PATH-(size_t)(leaf-path),L"native\\%ls",image)<0) return 101;
    HANDLE lock=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(lock==INVALID_HANDLE_VALUE) return 102;
    BY_HANDLE_FILE_INFORMATION file;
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
    if(mode!=CHECK){
        DWORD bytes=mode==BENCH?sizeof(Report):sizeof(PhaseReport);
        ULONGLONG rnd[2];
        if(BCryptGenRandom(NULL,(BYTE *)rnd,sizeof(rnd),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0 ||
           swprintf_s(name,96,L"Local\\Renew%016llX%016llX",rnd[0],rnd[1])<0) goto done;
        section=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,bytes,name);
        if(!section || GetLastError()==ERROR_ALREADY_EXISTS) goto done;
        report=MapViewOfFile(section,FILE_MAP_READ|FILE_MAP_WRITE,0,0,bytes);
        if(!report || swprintf_s(env,768,L"SystemRoot=%ls%cTEST_REPORT=\\Sessions\\%lu\\BaseNamedObjects\\%ls",
                                root,0,session,name+6)<0) goto done;
    } else if(swprintf_s(env,768,L"SystemRoot=%ls",root)<0) goto done;
    rc=104;
    if(!create_nt(&pi,path,env)) goto done;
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
    }
    DWORD code;
    rc=106;
    if(ResumeThread(pi.hThread)!=1 || WaitForSingleObject(pi.hProcess,60000)!=WAIT_OBJECT_0 ||
       !GetExitCodeProcess(pi.hProcess,&code)) goto done;
    if(code){
        fprintf(stderr,"%ls exit=0x%08lX\n",image,code);
        rc=107;
        goto done;
    }
    if(report){
        rc=108;
        if(report->owner!=GetCurrentProcessId() || report->worker!=pi.dwProcessId ||
           report->complete!=SAMPLES) goto done;
        if(mode==BENCH) summarize(&report->data);
        else {
            const PhaseReport *phases=(const PhaseReport *)report;
            if(phases->paired!=(unsigned)paired) goto done;
            rc=phase_results(phases,csv,0);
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
    CloseHandle(lock);
    return rc;
}

int wmain(int argc,WCHAR **argv)
{
    BOOL bench=argc==2 && !wcscmp(argv[1],L"--bench");
    BOOL phases=argc==2 && !wcscmp(argv[1],L"--phases");
    BOOL suspended=argc==2 && (!wcscmp(argv[1],L"--suspended") || !wcscmp(argv[1],L"--suspended-csv"));
    BOOL csv=argc==2 && (!wcscmp(argv[1],L"--phases-csv") || !wcscmp(argv[1],L"--suspended-csv"));
    if(argc!=1 && !bench && !phases && !csv && !suspended) return 2;
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) || !ordinary(GetCurrentProcess(),TRUE)) return 3;
    fprintf(csv?stderr:stdout,"Windows Native RID=%lu\n",level);
    if(suspended) return run(L"phases.exe",csv?SUSPENDED_CSV:SUSPENDED);
    if(phases || csv) return run(L"phases.exe",csv?PHASES_CSV:PHASES);
    int rc=run(L"fork.exe",CHECK);
    if(!rc) rc=run(L"check.exe",CHECK);
    if(!rc && bench) rc=run(L"bench.exe",BENCH);
    return rc;
}
