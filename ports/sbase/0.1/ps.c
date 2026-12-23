#include "core/nt-process.h"
#include <unistd.h>
#include "libc/stdio.h"

#include "libc/regex.h"
#include <sys/nxproc.h>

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
static int open_files(int argc,char **argv)
{
    int found=0,errors=0;
    puts("COMMAND       PID TYPE NAME");
    if(argc==1 || (argc==3 && !strcmp(argv[1],"-p"))){
        int target=argc==1?0:number(argv[2]);
        if(target<0) return 2;
        struct nx_process *list;
        int count=nx_processes(&list);
        if(count<0) return 1;
        for(int i=0;i<count;i++){
            if(!target || target==list[i].pid){
                printf("%-12s %5d txt  /bin/%s.exe\n",list[i].name,list[i].pid,list[i].name);
                found++;
            }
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
            if(users.ids[j]!=(ULONG_PTR)getpid() && nx_process_name((pid_t)users.ids[j],name)){
                printf("%-12s %5u REG  %s\n",name,(unsigned)users.ids[j],argv[i]);
                found++;
            }
        }
    }
    return errors || !found;
}

int main(int argc,char **argv)
{
    if(!strcmp(NX_NAME,"lsof")) return open_files(argc,argv);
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
    int failed=0,matched=0;
    if(kill){
        for(int j=i;j<argc;j++) if(number(argv[j])<1) return usage();
        for(;i<argc;i++){
            if(!nx_process_signal(number(argv[i]),NULL,sig)){
                fprintf(stderr,"kill: %s: unavailable or outside Nixspan\n",argv[i]);
                failed=1;
            }
        }
        return failed;
    }
    regex_t regex;
    if(grep && regcomp(&regex,argv[i],flags)) return usage();
    do{
        struct nx_process *list;
        int size=nx_processes(&list);
        if(size<0){
            fprintf(stderr,"%s: cannot list processes\n",NX_NAME);
            return 1;
        }
        if(top && !batch) fputs("\033[H\033[2J",stdout);
        if(!grep) puts(detail?"    PID    PPID   RSS(KiB)  THREADS CMD":"    PID    PPID CMD");
        for(int k=0;k<size;k++){
            const struct nx_process *p=&list[k];
            if(p->pid!=getpid() || !grep){
                const char *name=p->pid==getpid()?NX_NAME:p->name;
                unsigned id=(unsigned)p->pid;
                if(grep){
                    regmatch_t m;
                    if(!regexec(&regex,name,1,&m,0) && (!exact || (!m.rm_so && (size_t)m.rm_eo==strlen(name)))){
                        matched=1;
                        if(pkill){
                            if(!nx_process_signal(p->pid,name,sig)){
                                fprintf(stderr,"pkill: %u: permission denied\n",id);
                                failed=1;
                            }
                        }else if(show) printf("%u %s\n",id,name);
                        else printf("%u\n",id);
                    }
                }else{
                    unsigned parent=(unsigned)p->ppid;
                    printf("%7u %7u ",id,parent);
                    if(detail) printf("%10zu %8u ",(size_t)(p->resident/1024),p->threads);
                    puts(name);
                }
            }
        }
        free(list);
        if(ferror(stdout) || fflush(stdout)) return 1;
        if(count>0) count--;
        if(count) sleep((unsigned)delay);
    }while(count);
    if(grep) regfree(&regex);
    return failed || (grep && !matched);
}
