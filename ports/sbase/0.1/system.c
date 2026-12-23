#include "internal.h"
#include "libc/stdio.h"
#include <stddef.h>

#define IS(name) (!strcmp(NX_NAME,name))
typedef struct {
    ULONG reserved,timer,page_size,pages,low,high,granularity;
    ULONG_PTR minimum,maximum,affinity;
    BYTE processors;
} Basic;
_Static_assert(offsetof(Basic,processors)==offsetof(SYSTEM_BASIC_INFORMATION,NumberOfProcessors),"NT x64");

int main(int argc,char **argv)
{
    const char *opt=argc>1?argv[1]:"";
    if(argc>2) return 2;
    if(IS("id") || IS("groups")){
        if(IS("groups") || !strcmp(opt,"-un") || !strcmp(opt,"-gn") || !strcmp(opt,"-Gn")){
            puts("nixspan");
        }else if(!strcmp(opt,"-u")) printf("%u\n",getuid());
        else if(!strcmp(opt,"-g") || !strcmp(opt,"-G")) printf("%u\n",getgid());
        else if(!*opt) printf("uid=%u(nixspan) gid=%u(nixspan) groups=%u(nixspan)\n",getuid(),getgid(),getgid());
        else return 2;
        return 0;
    }
    if(IS("uptime")){
        struct { LONGLONG boot,now; BYTE tail[32]; } time;
        if(*opt && strcmp(opt,"-p")) return 2;
        if(NtQuerySystemInformation(SystemTimeOfDayInformation,&time,sizeof time,NULL)<0) return 1;
        long long seconds=(time.now-time.boot)/10000000;
        printf("up %lld days, %02lld:%02lld:%02lld\n",seconds/86400,seconds/3600%24,seconds/60%60,seconds%60);
        return 0;
    }
    Basic info;
    if(NtQuerySystemInformation(SystemBasicInformation,&info,sizeof info,NULL)<0) return 1;
    if(IS("nproc")){
        if(*opt && strcmp(opt,"--all")) return 2;
        printf("%u\n",(unsigned)info.processors);
        return 0;
    }
    struct { LONGLONG times[4]; ULONG io_counts[3],available; BYTE tail[2048]; } perf;
    if(NtQuerySystemInformation(SystemPerformanceInformation,&perf,sizeof perf,NULL)<0) return 1;
    unsigned long long scale=1024;
    if(!strcmp(opt,"-m") || !strcmp(opt,"-h")) scale*=1024;
    else if(!strcmp(opt,"-b")) scale=1;
    else if(*opt && strcmp(opt,"-k")) return 2;
    unsigned long long total=(unsigned long long)info.pages*info.page_size/scale;
    unsigned long long available=(unsigned long long)perf.available*info.page_size/scale;
    if(available>total) return 1;
    printf("             total         used    available\nMem (%s) %10llu %12llu %12llu\n",
           scale==1?"B":scale==1024?"KiB":"MiB",total,total-available,available);
    return 0;
}
