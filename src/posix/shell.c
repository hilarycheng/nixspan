#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static struct { FILE *stream;pid_t pid; } jobs[32];

static int collect(pid_t pid)
{
    int status;
    while(waitpid(pid,&status,0)<0) if(errno!=EINTR) return -1;
    return status;
}

int system(const char *command)
{
    if(!command) return access("/bin/bash",X_OK)==0;
    pid_t pid=fork();
    if(pid<0) return -1;
    if(!pid){
        execl("/bin/bash","bash","-c",command,(char *)NULL);
        _exit(127);
    }
    return collect(pid);
}

FILE *popen(const char *command,const char *mode)
{
    if(!command || !mode || (strcmp(mode,"r") && strcmp(mode,"w"))){errno=EINVAL;return NULL;}
    unsigned slot=0;
    while(slot<32 && jobs[slot].stream) ++slot;
    if(slot==32){errno=EMFILE;return NULL;}
    int f[2];
    if(pipe(f)) return NULL;
    int own=mode[0]=='w',child=1-own;
    FILE *stream=fdopen(f[own],mode);
    if(!stream){close(f[0]);close(f[1]);return NULL;}
    pid_t pid=fork();
    if(!pid){
        for(unsigned i=0;i<32;i++) if(jobs[i].stream) close(fileno(jobs[i].stream));
        close(f[own]);
        if(f[child]!=child){
            if(dup2(f[child],child)<0) _exit(127);
            close(f[child]);
        }
        execl("/bin/bash","bash","-c",command,(char *)NULL);
        _exit(127);
    }
    close(f[child]);
    if(pid<0){fclose(stream);return NULL;}
    jobs[slot].stream=stream;
    jobs[slot].pid=pid;
    return stream;
}

int pclose(FILE *stream)
{
    for(unsigned i=0;stream && i<32;i++){
        if(jobs[i].stream!=stream) continue;
        jobs[i].stream=NULL;
        int rc=fclose(stream);
        int status=collect(jobs[i].pid);
        return rc?-1:status;
    }
    errno=EINVAL;
    return -1;
}
