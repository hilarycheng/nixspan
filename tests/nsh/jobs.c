#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>
#include "jobs.h"

static int bind_fd(int fd,int dest)
{
    if(fd<0) return -1;
    if(fd==dest) return 0;
    int rc=dup2(fd,dest);
    close(fd);
    return rc<0?-1:0;
}

static int redirect(const Job *job)
{
    for(int i=0;i<job->count;i++){
        const Redirect *r=&job->redirs[i];
        if(!r->path){
            if(dup2(r->source,r->dest)<0) return -1;
        }else{
            int flags=r->dest?O_WRONLY|O_CREAT|(r->append?O_APPEND:O_TRUNC):O_RDONLY;
            if(bind_fd(open(r->path,flags,0600),r->dest)) return -1;
        }
    }
    return 0;
}

static void execute(Job *job)
{
    if(redirect(job)) _exit(126);
    execvp(job->args[0],job->args);
    _exit(errno==ENOENT?127:126);
}

int run_jobs(Job *jobs,int count)
{
    if(count!=1) return 2;
    pid_t pid=fork();
    if(!pid) execute(jobs);
    int status;
    if(pid<0 || waitpid(pid,&status,0)!=pid || !WIFEXITED(status)) return 125;
    return WEXITSTATUS(status);
}
