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
    const char *cmd=job->args[0];
    if(cmd[0]=='e' && cmd[1]=='c' && cmd[2]=='h' && cmd[3]=='o' && !cmd[4]){
        for(int j=1;job->args[j];j++){
            size_t len=0;
            while(job->args[j][len]) len++;
            if((j>1 && write(1," ",1)!=1) || write(1,job->args[j],len)!=(ssize_t)len) _exit(1);
        }
        _exit(write(1,"\n",1)==1?0:1);
    }
    execvp(cmd,job->args);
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

static int drain(int fd,int dest)
{
    static char buf[2048];
    int bad=0;
    for(;;){
        ssize_t n=read(fd,buf,sizeof buf);
        if(n<=0){
            close(fd);
            return n<0 || bad?125:0;
        }
        if(write(dest,buf,(size_t)n)!=n) bad=1;
    }
}

static int connect_terminal(int out[2],int err,int first,int last)
{
    close(out[0]);
    if(bind_fd(err,2)) return -1;
    if(last){
        if(bind_fd(out[1],1)) return -1;
    }else close(out[1]);
    if(first){
        int empty[2];
        if(channel(empty)) return -1;
        close(empty[1]);
        if(bind_fd(empty[0],0)) return -1;
    }
    return 0;
}

static int run_chain(Job *jobs,int count,int capture)
{
    if(count<1 || count>JOB_LIMIT) return 2;
    int out[2]={-1,-1},err[2]={-1,-1};
    pid_t reader=-1;
    if(capture){
        if(channel(err)) return 125;
        reader=fork();
        if(!reader){
            close(err[1]);
            _exit(drain(err[0],2));
        }
        close(err[0]);
        if(reader<0 || channel(out)){
            close(err[1]);
            if(reader>0) waitpid(reader,NULL,0);
            return 125;
        }
    }
    pid_t children[JOB_LIMIT];
    int started=0,prev=-1;
    for(int i=0;i<count;i++){
        int next[2]={-1,-1};
        if(i+1<count && channel(next)) break;
        pid_t pid=fork();
        if(!pid){
            if(next[0]>=0) close(next[0]);
            if(capture && connect_terminal(out,err[1],i==0,i==count-1)) _exit(125);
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
    int status,rc=0,failed=0;
    if(capture){
        close(err[1]);
        close(out[1]);
        if(drain(out[0],1)) failed=1;
        if(waitpid(reader,&status,0)!=reader || !WIFEXITED(status) || WEXITSTATUS(status)) failed=1;
    }
    for(int i=0;i<started;i++){
        if(waitpid(children[i],&status,0)!=children[i] || !WIFEXITED(status)) rc=125;
        else if(i==count-1) rc=WEXITSTATUS(status);
    }
    return started==count && !failed?rc:125;
}

int run_jobs(Job *jobs,int count){return run_chain(jobs,count,0);}

static int special(char c)
{
    return c==' ' || c=='\t' || c=='<' || c=='>' || c=='|' || c=='&' || c==';';
}

static char *token(const char **cursor,char **dst)
{
    const char *p=*cursor;
    char *start=*dst,quote=0;
    if(!*p || special(*p)) return NULL;
    while(*p){
        char c=*p;
        if(!quote && special(c)) break;
        ++p;
        if(quote && c==quote) quote=0;
        else if(!quote && (c=='\'' || c=='"')) quote=c;
        else *(*dst)++=c;
    }
    if(quote) return NULL;
    *(*dst)++=0;
    *cursor=p;
    return start;
}

/* A single command without redirections or a pipeline. Each inserted NUL
 * replaces whitespace, except for the last NUL reserved by the size check. */
int nsh_arguments(const char *p,char **args)
{
    static char buffer[4096];
    for(size_t i=0;p[i];i++) if(i>=sizeof buffer-1) return -1;
    char *dst=buffer;
    int n=0;
    for(;;){
        while(*p==' ' || *p=='\t') ++p;
        if(!*p) break;
        if(n==ARG_LIMIT || !(args[n]=token(&p,&dst))) return -1;
        ++n;
    }
    args[n]=NULL;
    return n;
}

int nsh_line(const char *p,int capture)
{
    static Job list[JOB_LIMIT];
    static char buffer[8192];
    size_t n=0;
    while(p[n]) if(++n>=4096) return NSH_SYNTAX;
    char *dst=buffer;
    int count=1,argc=0;
    Job *job=list;
    job->count=0;
    for(;;){
        while(*p==' ' || *p=='\t') ++p;
        if(!*p || *p=='|'){
            if(!argc) return NSH_SYNTAX;
            job->args[argc]=NULL;
            if(!*p) break;
            if(++count>JOB_LIMIT) return NSH_SYNTAX;
            ++p;
            ++job;
            job->count=argc=0;
            continue;
        }
        int dest=-1;
        if((*p=='1' || *p=='2') && p[1]=='>') dest=*p++-'0';
        if(*p=='>' || *p=='<'){
            if(job->count==REDIRECT_LIMIT) return NSH_SYNTAX;
            Redirect *r=&job->redirs[job->count++];
            char op=*p++;
            r->dest=dest>=0?dest:(op=='>');
            r->path=NULL;
            r->append=0;
            if(op=='>' && *p=='&'){
                ++p;
                if((*p!='1' && *p!='2') || (p[1] && !special(p[1]))) return NSH_SYNTAX;
                r->source=*p++-'0';
            }else{
                if(op=='>' && *p=='>'){r->append=1;++p;}
                while(*p==' ' || *p=='\t') ++p;
                r->path=token(&p,&dst);
                if(!r->path || !*r->path) return NSH_SYNTAX;
            }
        }else{
            if(argc==ARG_LIMIT) return NSH_SYNTAX;
            char *s=token(&p,&dst);
            if(!s) return NSH_SYNTAX;
            job->args[argc++]=s;
        }
    }
    return run_chain(list,count,capture);
}
