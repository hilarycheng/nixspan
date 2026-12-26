/* Nixspan read-only Windows backend for htop 3.5.3 (GPL-2.0-or-later). */
#include "config.h"
#include "Platform.h"
#include "ProcessTable.h"
#include "UnsupportedMachine.h"
#include "CPUMeter.h"
#include "SwapMeter.h"
#include <math.h>

__declspec(dllimport) LONG NTAPI NtQuerySystemInformation(ULONG,void*,ULONG,ULONG*);
typedef unsigned long long Ticks;
typedef struct { Ticks idle,kernel,user,dpc,interrupt; DWORD count; } Times;
typedef struct { UnsupportedProcess base; char owner[256]; Ticks cpu,start; } WinProcess;
static Times previous[65];
static double userLoad[65],kernelLoad[65];
static char username[256];
static struct passwd account={username,NULL,1};
/* PDCurses disables ENABLE_PROCESSED_INPUT. Deliver ETX to htop's own
   SIGINT handler on the input thread so it can restore the screen. */
int nx_wgetch(WINDOW *window){
    int key=wgetch(window);
    if(key!=3) return key;
    raise(SIGINT);
    return ERR;
}

struct passwd *getpwuid(unsigned id){return id==1?&account:NULL;}
struct passwd *getpwnam(const char *name){return _stricmp(name,username)?NULL:&account;}

static bool config_directory(char path[MAX_PATH],const char *child){
    size_t used=strlen(path);
    int n=snprintf(path+used,MAX_PATH-used,"\\%s",child);
    if(n<1 || (size_t)n>=MAX_PATH-used) return false;
    if(!CreateDirectoryA(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
    DWORD attrs=GetFileAttributesA(path);
    return attrs!=INVALID_FILE_ATTRIBUTES &&
           (attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))==FILE_ATTRIBUTE_DIRECTORY;
}

bool Platform_init(void){
    DWORD size=sizeof username;
    if(!GetUserNameA(username,&size) || !username[0] || strpbrk(username,"/\\:") ||
       !strcmp(username,".") || !strcmp(username,"..")) return false;
    account.pw_dir=getenv("HOME");
    /* Resolve the per-user config from the installation, not the shell's
       POSIX HOME or the directory being monitored. Keep user edits. */
    char module[MAX_PATH],config[MAX_PATH];
    DWORD len=GetModuleFileNameA(NULL,module,sizeof module);
    if(!len || len>=sizeof module || !username[0]) return false;
    char *leaf=strrchr(module,'\\');
    if(!leaf) return false;
    *leaf=0;
    leaf=strrchr(module,'\\');
    if(!leaf) return false;
    *leaf=0;
    strcpy(config,module);
    if(!config_directory(config,"home") || !config_directory(config,username) ||
       !config_directory(config,".config") || !config_directory(config,"htop") ||
       strlen(config)+sizeof "\\htoprc">sizeof config) return false;
    strcat(config,"\\htoprc");
    DWORD attrs=GetFileAttributesA(config);
    if(attrs!=INVALID_FILE_ATTRIBUTES && (attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))
        return false;
    if(attrs==INVALID_FILE_ATTRIBUTES){
        HANDLE file=CreateFileA(config,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if(file!=INVALID_HANDLE_VALUE){
            DWORD written;
            static const char defaults[]="config_reader_min_version=3\nheader_layout=two_50_50\n"
                  "column_meters_0=LeftCPUs2 Memory Hostname\n"
                  "column_meter_modes_0=1 1 2\n"
                  "column_meters_1=RightCPUs2 Tasks Uptime\n"
                  "column_meter_modes_1=1 2 2\n"
                  "screen:Main=PID USER PRIORITY NLWP M_RESIDENT PERCENT_CPU PERCENT_MEM TIME Command\n"
                  ".sort_key=PERCENT_CPU\n.sort_direction=-1\n";
            bool ok=WriteFile(file,defaults,sizeof defaults-1,&written,NULL) && written==sizeof defaults-1;
            CloseHandle(file);
            if(!ok) return false;
        }else if(GetLastError()!=ERROR_FILE_EXISTS) return false;
    }
    if(_putenv_s("HTOPRC",config)) return false;
    Settings_enableReadonly();
    return true;
}

Machine *Machine_new(UsersTable *users,uid_t uid){
    Machine *host=xCalloc(1,sizeof(UnsupportedMachine));
    Machine_init(host,users,uid);
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    host->existingCPUs=host->activeCPUs=info.dwNumberOfProcessors;
    return host;
}

void Machine_scan(Machine *host){
    MEMORYSTATUSEX mem={.dwLength=sizeof mem};
    if(GlobalMemoryStatusEx(&mem)){
        host->totalMem=mem.ullTotalPhys/1024;
        ((UnsupportedMachine*)host)->usedMem=(mem.ullTotalPhys-mem.ullAvailPhys)/1024;
    }
    Times sample[65]={0};
    ULONG bytes=0;
    if(NtQuerySystemInformation(8,sample+1,64*sizeof(Times),&bytes)<0) return;
    unsigned count=bytes/sizeof(Times);
    for(unsigned i=1;i<=count;i++){
        sample[0].user+=sample[i].user;
        sample[0].kernel+=sample[i].kernel;
        sample[0].idle+=sample[i].idle;
    }
    for(unsigned i=0;i<=count;i++){
        Ticks u=sample[i].user-previous[i].user,k=sample[i].kernel-previous[i].kernel;
        Ticks idle=sample[i].idle-previous[i].idle;
        if(u+k && k>=idle){
            userLoad[i]=100.0*u/(u+k);
            kernelLoad[i]=100.0*(k-idle)/(u+k);
        }
        previous[i]=sample[i];
    }
}

double Platform_setCPUValues(Meter *m,unsigned cpu){
    if(cpu>=65) return NAN;
    m->values[CPU_METER_NORMAL]=userLoad[cpu];
    m->values[CPU_METER_KERNEL]=kernelLoad[cpu];
    m->values[CPU_METER_FREQUENCY]=m->values[CPU_METER_TEMPERATURE]=NAN;
    m->curItems=3;
    return userLoad[cpu]+kernelLoad[cpu];
}
void Platform_setMemoryValues(Meter *m){
    m->total=m->host->totalMem;
    m->values[0]=((const UnsupportedMachine*)m->host)->usedMem;
    m->values[1]=NAN;
    m->curItems=1;
}
void Platform_setSwapValues(Meter *m){
    m->total=0;
    m->values[SWAP_METER_USED]=NAN;
}
int Platform_getUptime(void){return (int)(GetTickCount64()/1000);}
void Platform_getHostname(char *buf,size_t len){
    DWORD n=(DWORD)len;
    if(!GetComputerNameA(buf,&n) && len) *buf=0;
}
const char *Platform_getRelease(void){return "Windows x64";}
void Platform_getLoadAverage(double *a,double *b,double *c){*a=*b=*c=NAN;}
void Platform_getFileDescriptors(double *used,double *max){*used=*max=NAN;}

static Process *newProcess(const Machine *host){
    Process *p=xCalloc(1,sizeof(WinProcess));
    Object_setClass(p,Class(UnsupportedProcess));
    Process_init(p,host);
    return p;
}

static void owner(WinProcess *proc,HANDLE h){
    HANDLE token;
    strcpy(proc->owner,"?");
    if(!OpenProcessToken(h,TOKEN_QUERY,&token)) return;
    union {TOKEN_USER user; BYTE storage[512];} data;
    char domain[256];
    SID_NAME_USE type;
    DWORD n,sz=sizeof proc->owner,ds=sizeof domain;
    if(GetTokenInformation(token,TokenUser,&data,sizeof data,&n))
        LookupAccountSidA(NULL,data.user.User.Sid,proc->owner,&sz,domain,&ds,&type);
    CloseHandle(token);
}

static Ticks ticks(FILETIME t){return ((Ticks)t.dwHighDateTime<<32)|t.dwLowDateTime;}
void ProcessTable_goThroughEntries(ProcessTable *table){
    const Machine *host=table->super.host;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32 entry={.dwSize=sizeof entry};
    for(BOOL ok=Process32First(snapshot,&entry);ok;ok=Process32Next(snapshot,&entry)){
        DWORD pid=entry.th32ProcessID;
        if(!pid) continue;
        bool found=false;
        Process *p=ProcessTable_getProcess(table,pid,&found,newProcess);
        WinProcess *win=(WinProcess*)p;
        Process_setParent(p,entry.th32ParentProcessID);
        Process_setThreadGroup(p,pid);
        Process_updateComm(p,entry.szExeFile);
        Process_updateCmdline(p,entry.szExeFile,0,strlen(entry.szExeFile));
        p->super.updated=p->super.show=true;
        p->priority=entry.pcPriClassBase;
        p->nice=PROCESS_NICE_UNKNOWN;
        p->nlwp=entry.cntThreads;
        p->state=UNKNOWN;
        p->percent_cpu=0;
        if(!found) strcpy(win->owner,"?");
        HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(h){
            FILETIME start,end,kernel,user;
            if(GetProcessTimes(h,&start,&end,&kernel,&user)){
                Ticks now=ticks(kernel)+ticks(user);
                if(!found || win->start!=ticks(start)){
                    owner(win,h);
                    win->start=ticks(start);
                    p->starttime_ctime=(time_t)(win->start/10000000ULL)-11644473600LL;
                    Process_fillStarttimeBuffer(p);
                }else if(host->monotonicMs>host->prevMonotonicMs && now>=win->cpu){
                    p->percent_cpu=(now-win->cpu)/100.0/(host->monotonicMs-host->prevMonotonicMs);
                    if(now>win->cpu){p->state=RUNNING;table->runningTasks++;}
                }
                win->cpu=now;
                p->time=now/100000;
            }
            PROCESS_MEMORY_COUNTERS_EX mem={.cb=sizeof mem};
            if(GetProcessMemoryInfo(h,(PROCESS_MEMORY_COUNTERS*)&mem,sizeof mem)){
                p->m_resident=mem.WorkingSetSize/1024;
                p->percent_mem=host->totalMem?100.0*p->m_resident/host->totalMem:0;
            }
            CloseHandle(h);
        }
        p->user=win->owner;
        p->st_uid=_stricmp(win->owner,username)?(uid_t)-1:1;
        Process_updateCPUFieldWidths(p->percent_cpu);
        table->userlandThreads+=entry.cntThreads-1;
        table->totalTasks+=entry.cntThreads;
        if(!found) ProcessTable_add(table,p);
    }
    CloseHandle(snapshot);
}
