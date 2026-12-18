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

static int channel(int ends[2])
{
    if(pipe(ends)) return -1;
    for(int i=0;i<2;i++){
        if(ends[i]>=3) continue;
        int fd=fcntl(ends[i],F_DUPFD,3);
        if(fd<0){
            close(ends[0]);
            close(ends[1]);
            return -1;
        }
        close(ends[i]);
        ends[i]=fd;
    }
    return 0;
}

int run_jobs(Job *jobs,int count)
{
    if(count<1 || count>JOB_LIMIT) return 2;
    pid_t children[JOB_LIMIT];
    int started=0,prev=-1;
    for(int i=0;i<count;i++){
        int next[2]={-1,-1};
        if(i+1<count && channel(next)) break;
        pid_t pid=fork();
        if(!pid){
            if(next[0]>=0) close(next[0]);
            if(prev>=0 && bind_fd(prev,0)) _exit(125);
            if(next[1]>=0 && bind_fd(next[1],1)) _exit(125);
            execute(&jobs[i]);
        }
        if(prev>=0) close(prev);
        if(next[1]>=0) close(next[1]);
        prev=next[0];
        if(pid<0) break;
        children[started++]=pid;
    }
    if(prev>=0) close(prev);
    int status,rc=0;
    for(int i=0;i<started;i++){
        if(waitpid(children[i],&status,0)!=children[i] || !WIFEXITED(status)) rc=125;
        else if(i==count-1) rc=WEXITSTATUS(status);
    }
    return started==count?rc:125;
}
