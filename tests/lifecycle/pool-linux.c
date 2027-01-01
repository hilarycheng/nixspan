#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static long long tick(void)
{
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)) exit(2);
    return (long long)t.tv_sec*1000000000+t.tv_nsec;
}

int main(void)
{
    if(!getuid() || geteuid()!=getuid()) return 1;
    char *env[]={"TZ=UTC0",NULL};
    char *date[]={"date","-u","+%s",NULL},*yes[]={"true",NULL};
    FILE *info=fopen("/proc/self/statm","r");
    long resident;
    if(!info || fscanf(info,"%*d%ld",&resident)!=1) return 1;
    fclose(info);
    printf("memory,linux,parent,%ld,0\n",resident*(sysconf(_SC_PAGESIZE)/1024));
    for(int paced=0;paced<=1;paced++) for(int i=0;i<218;i++){
        if(paced && nanosleep(&(struct timespec){0,60000000},NULL)) return 1;
        int fd[2],status,stamp=(i/2)%2 ^ (i==217);
        long long start=tick();
        if(stamp && pipe(fd)) return 1;
        pid_t child=fork();
        if(child<0) return 1;
        if(!child){
            if(stamp){
                if(dup2(fd[1],1)<0) _exit(126);
                close(fd[1]);
                close(fd[0]);
            }else close(1);
            close(0);
            close(2);
            execve("./command",stamp?date:yes,env);
            _exit(127);
        }
        if(stamp) close(fd[1]);
        struct rusage usage;
        if(wait4(child,&status,0,&usage)!=child || !WIFEXITED(status) || WEXITSTATUS(status)) return 1;
        if(stamp){
            char value[32]={0};
            if(read(fd[0],value,sizeof value-1)!=11 || value[10]!='\n' || atol(value)<1600000000) return 1;
            close(fd[0]);
        }
        long long ns=tick()-start;
        if(i>=20) printf("time,%s,%s,exec,%lld,%ld\n",paced?"linux-paced":"linux",stamp?"date":"true",ns,usage.ru_maxrss);
    }
    return 0;
}
