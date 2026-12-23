#include "core/nt-process.h"
#include <unistd.h>
#include "libc/stdio.h"

#include <sys/nxproc.h>

static int number(const char *arg)
{
    char *end;
    long long value=strtoll(arg,&end,10);
    return *arg && !*end && value>0 && value<=INT_MAX?(int)value:-1;
}

#include <fcntl.h>
HANDLE rt_file(int);
NTSYSAPI NTSTATUS NTAPI NtQueryInformationFile(HANDLE,PIO_STATUS_BLOCK,PVOID,ULONG,FILE_INFORMATION_CLASS);

/* FileProcessIdsUsingFileInformation supplies openers for an explicit
   file. Filter those PIDs through the same installation check as ps. */
int main(int argc,char **argv)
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
