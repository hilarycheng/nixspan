#include <config.h>
#include <sys/file.h>
#include <sys/nxproc.h>
#include <stdlib.h>
#include <poll.h>
#include "misc.h"

int usleep(unsigned us){return poll(NULL,0,(int)(us/1000+!!(us%1000)));}
int procps_ns_get_id(const char *name){(void)name;errno=ENOTSUP;return -1;}
int procps_ns_read_pid(int pid,struct procps_ns *ns){(void)pid;(void)ns;errno=ENOTSUP;return -1;}
int sigqueue(pid_t pid,int sig,union sigval val)
{
    (void)pid;(void)sig;(void)val;
    errno=ENOTSUP;
    return -1;
}
int flock(int fd,int op){(void)fd;(void)op;errno=ENOTSUP;return -1;}
pid_t nx_procps_getsid(pid_t pid)
{
    if(!pid) pid=getpid();
    struct nx_process *rows;
    int count=nx_processes(&rows);
    if(count<0) return -1;
    pid_t result=-1;
    for(int i=0;i<count;i++) if(rows[i].pid==pid){result=rows[i].session;break;}
    free(rows);
    if(result<0) errno=ESRCH;
    return result;
}
