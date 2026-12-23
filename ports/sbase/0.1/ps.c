#include "core/nt-process.h"
#include <unistd.h>
#include "libc/stdio.h"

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

#include "libc/regex.h"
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

static int number(const char *arg)
{
    char *end;
    long long value=strtoll(arg,&end,10);
    return *arg && !*end && value>0 && value<=INT_MAX?(int)value:-1;
}

static int usage(void)
{
    fprintf(stderr,"usage: %s %s\n",NX_NAME,
        !strcmp(NX_NAME,"top")?"[-b] [-n count] [-d seconds]":
        !strcmp(NX_NAME,"kill")?"[-0|-9|-15] pid ...":
        !strcmp(NX_NAME,"pgrep")?"[-ilx] pattern":
        !strcmp(NX_NAME,"pkill")?"[-ix] [-0|-9|-15] pattern":"[-e | -ef | aux]");
    return 2;
}

#include <fcntl.h>
HANDLE rt_file(int);
NTSYSAPI NTSTATUS NTAPI NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);

/* FileProcessIdsUsingFileInformation supplies openers for an explicit
   file. Filter those PIDs through the same installation check as ps. */
static int open_files(const UNICODE_STRING *bin,int argc,char **argv)
{
    int found=0,errors=0;
    puts("COMMAND       PID TYPE NAME");
    if(argc==1 || (argc==3 && !strcmp(argv[1],"-p"))){
        int target=argc==1?0:number(argv[2]);
        if(target<0) return 2;
        SYSTEM_PROCESS_INFORMATION *list=snapshot();
        if(!list) return 1;
        for(SYSTEM_PROCESS_INFORMATION *p=list;;){
            int pid=(int)(ULONG_PTR)p->UniqueProcessId;
            char name[65];
            if(pid && (!target || target==pid) && command(p->UniqueProcessId,bin,name)){
                printf("%-12s %5d txt  /bin/%s.exe\n",name,pid,name);
                found++;
            }
            if(!p->NextEntryOffset) break;
            p=(SYSTEM_PROCESS_INFORMATION *)((BYTE *)p+p->NextEntryOffset);
        }
        free(list);
    }else for(int i=1;i<argc;i++){
        int fd=open(argv[i],O_RDONLY);
        if(fd<0){perror(argv[i]);errors=1;continue;}
        static struct { ULONG count; ULONG_PTR ids[4096]; } users;
        IO_STATUS_BLOCK io;
        NTSTATUS status=NtQueryInformationFile(rt_file(fd),&io,&users,sizeof users,(FILE_INFORMATION_CLASS)47);
        close(fd);
        if(status || users.count>4096){fprintf(stderr,"lsof: cannot query %s\n",argv[i]);errors=1;continue;}
        for(ULONG j=0;j<users.count;j++){
            char name[65];
            if(users.ids[j]!=(ULONG_PTR)getpid() && command((HANDLE)users.ids[j],bin,name)){
                printf("%-12s %5u REG  %s\n",name,(unsigned)users.ids[j],argv[i]);
                found++;
            }
        }
    }
    return errors || !found;
}

int main(int argc,char **argv)
{
    if(!strcmp(NX_NAME,"lsof")){
        WCHAR path[512];
        UNICODE_STRING dir;
        if(!image((HANDLE)(ULONG_PTR)getpid(),&dir,path)) return 1;
        while(dir.Length && path[dir.Length/2-1]!='\\') dir.Length-=2;
        return dir.Length?open_files(&dir,argc,argv):1;
    }
    int top=!strcmp(NX_NAME,"top"),kill=!strcmp(NX_NAME,"kill");
    int pkill=!strcmp(NX_NAME,"pkill"),grep=pkill || !strcmp(NX_NAME,"pgrep");
    int detail=top,sig=15,exact=0,show=0,flags=REG_EXTENDED,batch=!isatty(1);
    int count=top && !batch?-1:1,delay=2,i=1;
    for(;i<argc && argv[i][0]=='-';i++){
        char *a=argv[i]+1;
        if(!strcmp(a,"-")){i++;break;}
        if((kill || pkill) && !strcmp(a,"0")) sig=0;
        else if((kill || pkill) && (!strcmp(a,"9") || !strcmp(a,"KILL"))) sig=9;
        else if((kill || pkill) && (!strcmp(a,"15") || !strcmp(a,"TERM"))) sig=15;
        else if(grep && *a){
            for(;*a;a++){
                if(*a=='i') flags|=REG_ICASE;
                else if(*a=='l' && !pkill) show=1;
                else if(*a=='x') exact=1;
                else return usage();
            }
        }else if(top && !strcmp(a,"b")) batch=1;
        else if(top && (*a=='n' || *a=='d')){
            int v=number(a[1]?a+1:++i<argc?argv[i]:"");
            if(v<1) return usage();
            if(*a=='n') count=v; else delay=v;
        }else if(!strcmp(NX_NAME,"ps") && (!strcmp(a,"e") || !strcmp(a,"ef") || !strcmp(a,"aux")))
            detail=!strcmp(a,"aux");
        else return usage();
    }
    if(!strcmp(NX_NAME,"ps") && i<argc && !strcmp(argv[i],"aux")){detail=1;i++;}
    if(kill?i==argc:argc-i!=grep) return usage();
    HANDLE self=(HANDLE)(ULONG_PTR)getpid();
    WCHAR text[512];
    UNICODE_STRING bin;
    if(!image(self,&bin,text)) return 1;
    while(bin.Length && text[bin.Length/2-1]!='\\') bin.Length-=2;
    if(!bin.Length) return 1;
    int failed=0,matched=0;
    if(kill){
        for(int j=i;j<argc;j++) if(number(argv[j])<1) return usage();
        for(;i<argc;i++){
            HANDLE pid=(HANDLE)(ULONG_PTR)number(argv[i]);
            char name[65];
            if(pid==self || !command(pid,&bin,name) || !signal_process(pid,&bin,name,sig)){
                fprintf(stderr,"kill: %s: unavailable or outside Nixspan\n",argv[i]);
                failed=1;
            }
        }
        return failed;
    }
    regex_t regex;
    if(grep && regcomp(&regex,argv[i],flags)) return usage();
    do{
        SYSTEM_PROCESS_INFORMATION *list=snapshot();
        if(!list){
            fprintf(stderr,"%s: cannot list processes\n",NX_NAME);
            return 1;
        }
        if(top && !batch) fputs("\033[H\033[2J",stdout);
        if(!grep) puts(detail?"    PID    PPID   RSS(KiB)  THREADS CMD":"    PID    PPID CMD");
        for(SYSTEM_PROCESS_INFORMATION *p=list;;){
            HANDLE pid=p->UniqueProcessId;
            char name[65]=NX_NAME;
            if(p->NumberOfThreads && pid && (pid==self?!grep:command(pid,&bin,name))){
                unsigned id=(unsigned)(ULONG_PTR)pid;
                if(grep){
                    regmatch_t m;
                    if(!regexec(&regex,name,1,&m,0) && (!exact || (!m.rm_so && (size_t)m.rm_eo==strlen(name)))){
                        matched=1;
                        if(pkill){
                            if(!signal_process(pid,&bin,name,sig)){
                                fprintf(stderr,"pkill: %u: permission denied\n",id);
                                failed=1;
                            }
                        }else if(show) printf("%u %s\n",id,name);
                        else printf("%u\n",id);
                    }
                }else{
                    unsigned parent=pid==self?(unsigned)getppid():(unsigned)(ULONG_PTR)p->Reserved2;
                    printf("%7u %7u ",id,parent);
                    if(detail) printf("%10zu %8u ",p->WorkingSetSize/1024,(unsigned)p->NumberOfThreads);
                    puts(name);
                }
            }
            if(!p->NextEntryOffset) break;
            p=(SYSTEM_PROCESS_INFORMATION *)((BYTE *)p+p->NextEntryOffset);
        }
        free(list);
        if(ferror(stdout) || fflush(stdout)) return 1;
        if(count>0) count--;
        if(count) sleep((unsigned)delay);
    }while(count);
    if(grep) regfree(&regex);
    return failed || (grep && !matched);
}
