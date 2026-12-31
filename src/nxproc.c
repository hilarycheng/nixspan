#include "core/nt-process.h"
#include <unistd.h>
#include <sys/nxproc.h>
#include <errno.h>
#include <stddef.h>
#include "libc/stdlib.h"

NTSYSAPI BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING,PCUNICODE_STRING,BOOLEAN);

/* SystemProcessIdInformation returns the NT image path without opening a
   process handle. Pool workers intentionally have a private process ACL. */
static int image(HANDLE pid,UNICODE_STRING *path,WCHAR text[512])
{
    struct { HANDLE pid; UNICODE_STRING name; } query={pid,{0,512*sizeof(WCHAR),text}};
    if(NtQuerySystemInformation((SYSTEM_INFORMATION_CLASS)88,&query,sizeof query,NULL)<0 ||
       query.name.Buffer!=text || !query.name.Length || query.name.Length>512*sizeof(WCHAR) ||
       query.name.Length%sizeof(WCHAR)) return 0;
    *path=query.name;
    return 1;
}

static SYSTEM_PROCESS_INFORMATION *snapshot(void)
{
    ULONG size=256*1024;
    for(;;){
        SYSTEM_PROCESS_INFORMATION *list=malloc(size);
        if(!list) return NULL;
        ULONG used=0;
        NTSTATUS status=NtQuerySystemInformation(SystemProcessInformation,list,size,&used);
        if(status>=0) return list;
        free(list);
        if((ULONG)status!=0xc0000004 || used>64*1024*1024 || size>=64*1024*1024) return NULL;
        size=used>size?used+65536:size*2;
    }
}

static int command(HANDLE pid,const UNICODE_STRING *bin,char name[65])
{
    WCHAR text[512];
    UNICODE_STRING path;
    if(!image(pid,&path,text)) return 0;
    unsigned start=bin->Length/2,end=path.Length/2;
    if(end<=start+4 || end>start+68) return 0;
    path.Length=bin->Length;
    UNICODE_STRING ext={8,8,text+end-4};
    const UNICODE_STRING exe={8,8,L".exe"};
    if(!RtlEqualUnicodeString(&path,bin,TRUE) || !RtlEqualUnicodeString(&ext,&exe,TRUE)) return 0;
    for(unsigned i=start;i<end-4;i++){
        WCHAR c=text[i];
        if(c<' ' || c>'~' || c=='\\' || c=='/') return 0;
        name[i-start]=(char)c;
    }
    name[end-4-start]=0;
    return 1;
}

NTSYSAPI NTSTATUS NTAPI NtOpenProcess(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,CLIENT_ID *);
NTSYSAPI NTSTATUS NTAPI NtTerminateProcess(HANDLE,NTSTATUS);

/* Revalidate the image on the exact handle being signalled. Never act on
   a numeric PID alone, even if it was in the preceding snapshot. */
static int signal_process(HANDLE pid,const UNICODE_STRING *bin,const char *name,int sig)
{
    if(!sig) return 1;
    CLIENT_ID id={pid,NULL};
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa};
    HANDLE process;
    if(NtOpenProcess(&process,PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE,&oa,&id)<0)
        return 0;
    struct { UNICODE_STRING path; WCHAR text[512]; } actual;
    unsigned n=(unsigned)strlen(name);
    int ok=NtQueryInformationProcess(process,ProcessImageFileName,&actual,sizeof actual,NULL)>=0 &&
        actual.path.Buffer==actual.text && actual.path.Length==bin->Length+2*(n+4);
    if(ok){
        UNICODE_STRING dir={bin->Length,bin->Length,actual.text};
        ok=RtlEqualUnicodeString(&dir,bin,TRUE);
        for(unsigned i=0;i<n && ok;i++) ok=actual.text[bin->Length/2+i]==name[i];
        UNICODE_STRING ext={8,8,actual.text+bin->Length/2+n},exe={8,8,L".exe"};
        ok=ok && RtlEqualUnicodeString(&ext,&exe,TRUE) && NtTerminateProcess(process,128+sig)>=0;
    }
    NtClose(process);
    return ok;
}

static int installation(UNICODE_STRING *bin,WCHAR text[512])
{
    if(!image((HANDLE)(ULONG_PTR)getpid(),bin,text)) return 0;
    while(bin->Length && text[bin->Length/2-1]!='\\') bin->Length-=2;
    return bin->Length!=0;
}

int nx_process_name(pid_t id,char name[65])
{
    WCHAR text[512];
    UNICODE_STRING bin;
    return id>0 && name && installation(&bin,text) && command((HANDLE)(ULONG_PTR)id,&bin,name);
}

int nx_process_signal(pid_t id,const char *expected,int sig)
{
    WCHAR text[512];
    UNICODE_STRING bin;
    HANDLE pid=(HANDLE)(ULONG_PTR)id;
    char name[65];
    if(id<=0 || id==getpid() || (sig && sig!=9 && sig!=15) ||
       !installation(&bin,text) || !command(pid,&bin,name) ||
       (expected && strcmp(expected,name))) return 0;
    return signal_process(pid,&bin,name,sig);
}

int nx_processes(struct nx_process **result)
{
    WCHAR text[512];
    UNICODE_STRING bin;
    if(!result){errno=EINVAL;return -1;}
    *result=NULL;
    if(!installation(&bin,text)){errno=EIO;return -1;}
    SYSTEM_PROCESS_INFORMATION *list=snapshot();
    if(!list){errno=EIO;return -1;}
    struct nx_process *rows=NULL;
    int count=0,capacity=0;
    for(SYSTEM_PROCESS_INFORMATION *p=list;;){
        struct nx_process row={0};
        if(p->NumberOfThreads && p->UniqueProcessId && command(p->UniqueProcessId,&bin,row.name)){
            if(count==capacity){
                capacity=capacity?capacity*2:32;
                struct nx_process *next=reallocarray(rows,(size_t)capacity,sizeof row);
                if(!next){free(rows);free(list);errno=ENOMEM;return -1;}
                rows=next;
            }
            row.pid=(pid_t)(ULONG_PTR)p->UniqueProcessId;
            row.ppid=row.pid==getpid()?getppid():(pid_t)(ULONG_PTR)p->Reserved2;
            row.threads=p->NumberOfThreads;
            row.state='S';
            const SYSTEM_THREAD_INFORMATION *threads=(const SYSTEM_THREAD_INFORMATION *)(p+1);
            unsigned suspended=0;
            for(ULONG i=0;i<row.threads;i++){
                ULONG state=threads[i].ThreadState;
                if(state==1 || state==2 || state==3 || state==7){row.state='R';break;}
                if(state==5 && threads[i].WaitReason==5) suspended++;
            }
            if(suspended==row.threads) row.state='T';
            row.handles=p->HandleCount;
            row.session=p->SessionId;
            row.priority=p->BasePriority;
            row.resident=p->WorkingSetSize;
            row.virtual_size=p->VirtualSize;
            /* CreateTime, UserTime and KernelTime in the NT x64 layout. */
            _Static_assert(offsetof(SYSTEM_PROCESS_INFORMATION,ImageName)==56,"NT x64");
            memcpy(&row.created,p->Reserved1+24,8);
            memcpy(&row.user,p->Reserved1+32,8);
            memcpy(&row.kernel,p->Reserved1+40,8);
            rows[count++]=row;
        }
        if(!p->NextEntryOffset) break;
        p=(SYSTEM_PROCESS_INFORMATION *)((BYTE *)p+p->NextEntryOffset);
    }
    free(list);
    *result=rows;
    return count;
}

int rt_process_ticks(HANDLE process,long long *user,long long *kernel)
{
    struct { LONGLONG created,exited,kernel,user; } times;
    if(NtQueryInformationProcess(process,(PROCESSINFOCLASS)4,&times,sizeof times,NULL)<0) return -1;
    *user=times.user;
    *kernel=times.kernel;
    return 0;
}

long long rt_peak_rss(HANDLE process)
{
    /* ProcessVmCounters, original VM_COUNTERS layout. */
    struct {
        SIZE_T peak_virtual,virtual_bytes;
        ULONG faults;
        SIZE_T peak_working,working,peak_paged,paged,peak_nonpaged,nonpaged,pagefile,peak_pagefile;
    } vm;
    if(NtQueryInformationProcess(process,(PROCESSINFOCLASS)3,&vm,sizeof vm,NULL)<0) return -1;
    return (long long)(vm.peak_working/1024);
}

long long nx_process_clock(void)
{
    long long user,kernel;
    if(rt_process_ticks((HANDLE)(LONG_PTR)-1,&user,&kernel)){errno=EIO;return -1;}
    return (kernel+user)/10;
}

int nx_system_times(unsigned long long *boot,unsigned long long *now,unsigned long long *bytes)
{
    struct { ULONGLONG boot,now; BYTE tail[32]; } clock;
    struct { ULONG reserved,timer,page_size,pages; BYTE tail[48]; } info;
    if(NtQuerySystemInformation(SystemTimeOfDayInformation,&clock,sizeof clock,NULL)<0 ||
       NtQuerySystemInformation(SystemBasicInformation,&info,sizeof info,NULL)<0 ||
       clock.now<clock.boot || !info.pages || !info.page_size){errno=EIO;return -1;}
    *boot=clock.boot;
    *now=clock.now;
    *bytes=(ULONGLONG)info.pages*info.page_size;
    return 0;
}

int nx_cpu_times(struct nx_ticks *out,unsigned cap)
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION data[64];
    ULONG length=0;
    if(NtQuerySystemInformation((SYSTEM_INFORMATION_CLASS)8,data,sizeof data,&length)<0 ||
       !length || length>sizeof data || length%sizeof *data || length/sizeof *data>cap){
        errno=EIO;
        return -1;
    }
    for(unsigned i=0;i<length/sizeof *data;i++){
        out[i].user=data[i].UserTime.QuadPart/100000;
        out[i].idle=data[i].IdleTime.QuadPart/100000;
        out[i].system=(data[i].KernelTime.QuadPart-data[i].IdleTime.QuadPart)/100000;
    }
    return (int)(length/sizeof *data);
}

int nx_memory(unsigned long long *total,unsigned long long *avail)
{
    struct { LONGLONG times[4]; ULONG io_counts[3],available; BYTE tail[2048]; } perf;
    unsigned long long boot,now;
    if(nx_system_times(&boot,&now,total) ||
       NtQuerySystemInformation(SystemPerformanceInformation,&perf,sizeof perf,NULL)<0){
        errno=EIO;
        return -1;
    }
    *avail=(ULONGLONG)perf.available*4096;
    return *avail<=*total?0:-1;
}
