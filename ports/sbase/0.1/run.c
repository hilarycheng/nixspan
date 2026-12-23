#define _CRT_SECURE_NO_WARNINGS
#include "internal.h"
#include "libc/stdio.h"
#include <fcntl.h>
#include <stdint.h>

API NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);
API NtDelayExecution(BOOLEAN,PLARGE_INTEGER);
static long long millis(void)
{
    LARGE_INTEGER t,f;
    if(NtQueryPerformanceCounter(&t,&f) || f.QuadPart<=0) _exit(125);
    return t.QuadPart/f.QuadPart*1000+t.QuadPart%f.QuadPart*1000/f.QuadPart;
}

static int path(char out[80],const char *name)
{
    if(!strncmp(name,"/usr/bin/",9)) name+=9;
    else if(!strncmp(name,"/bin/",5)) name+=5;
    if(!*name || strchr(name,'/') || strlen(name)>68) return -1;
    snprintf(out,80,"/bin/%s",name);
    return 0;
}

static int run(char **args,long long timeout,int timed)
{
    char file[80];
    long long start=millis();
    int status,id=path(file,*args)?-1:rt_run_tool(file,args);
    if(id<0){
        fprintf(stderr,"%s: cannot run %s\n",NX_NAME,*args);
        return 127;
    }
    if(timeout){
        LARGE_INTEGER delay={.QuadPart=-100000};
        for(;;){
            int done=waitpid(id,&status,WNOHANG);
            if(done<0) return 125;
            if(done) break;
            if(millis()-start>=timeout){
                if(rt_stop_child(id,15)) return 125;
                waitpid(id,&status,0);
                return 124;
            }
            NtDelayExecution(FALSE,&delay);
        }
    }else if(waitpid(id,&status,0)!=id) return 125;
    if(timed){
        long long ms=millis()-start;
        fprintf(stderr,"real %lld.%03llds\n",ms/1000,ms%1000);
    }
    return WIFEXITED(status)?WEXITSTATUS(status):128+WTERMSIG(status);
}

static int envcmd(char **args)
{
    while(*args){
        if(!strcmp(*args,"-i")){
            while(*environ){
                char *key=malloc(strlen(*environ)+1);
                if(key) memcpy(key,*environ,strlen(*environ)+1);
                if(!key) return 1;
                char *eq=strchr(key,'=');
                if(!eq) return 1;
                *eq=0;
                if(unsetenv(key)) return 1;
                free(key);
            }
        }else if(!strcmp(*args,"-u")){
            if(!*++args || unsetenv(*args)) return 2;
        }else if(!strcmp(*args,"--")){args++;break;}
        else{
            char *eq=strchr(*args,'=');
            if(!eq) break;
            *eq=0;
            if(setenv(*args,eq+1,1)) return 2;
        }
        args++;
    }
    if(*args) return run(args,0,0);
    for(char **e=environ;*e;e++) puts(*e);
    return ferror(stdout);
}

static int positive(char *s)
{
    char *end;
    if(!s) return -1;
    long long n=strtoll(s,&end,10);
    return n>0 && n<=INT_MAX && !*end?(int)n:-1;
}

static int xargs(char **args)
{
    int zero=0,skip=0,limit=256;
    while(*args && **args=='-'){
        char *a=*args++;
        if(!strcmp(a,"-0")) zero=1;
        else if(!strcmp(a,"-r")) skip=1;
        else if(!strncmp(a,"-n",2)){
            limit=positive(a[2]?a+2:*args++);
            if(limit<1 || limit>512) return 2;
        }else if(!strcmp(a,"--")) break;
        else return 2;
    }
    char *cmd[769];
    static char data[16384];
    int base=0,n=0,used=0,quote=0,word=0,ran=0,rc=0;
    while(*args){
        if(base>=256) return 2;
        cmd[base++]=*args++;
    }
    if(!base) cmd[base++]="echo";
    for(;;){
        int c=getchar();
        if(c==EOF && (quote || ferror(stdin))) return 1;
        if(c==EOF || (zero?!c:(!quote && (c==' ' || c=='\n' || c=='\t' || c=='\r')))){
            if(word || (zero && !c)){
                if(used>=(int)sizeof data) return 1;
                if(!word) cmd[base+n]=data+used;
                data[used++]=0;
                n++;
                word=0;
            }
            if(n==limit || (c==EOF && (n || (!skip && !ran)))){
                cmd[base+n]=NULL;
                int code=run(cmd,0,0);
                if(code==127) return code;
                if(code) rc=123;
                n=used=0;
                ran=1;
            }
            if(c==EOF) return rc;
            continue;
        }
        if(!word){cmd[base+n]=data+used;word=1;}
        if(!zero){
            if(c==quote && quote){quote=0;continue;}
            if(!quote && (c=='\'' || c=='"')){quote=c;continue;}
            if(!quote && c=='\\' && (c=getchar())==EOF) return 1;
        }
        if(used>=(int)sizeof data-1) return 1;
        data[used++]=(char)c;
    }
}

int main(int argc,char **argv)
{
    char **a=argv+1;
    if(!strcmp(NX_NAME,"which")){
        if(argc<2 || rt_tool_lookup()) return 1;
        int rc=0;
        for(;*a;a++){
            char file[80];
            if(path(file,*a) || access(file,X_OK)) rc=1;
            else puts(file);
        }
        return rc;
    }
    if(!strcmp(NX_NAME,"env")) return envcmd(a);
    if(!strcmp(NX_NAME,"xargs")) return xargs(a);
    if(!*a) return 2;
    if(!strcmp(NX_NAME,"timeout")){
        char *end;
        long long n=strtoll(*a,&end,10);
        if(end==*a || n<0 || n>INT_MAX || (*end && strcmp(end,"s")) || !a[1]) return 2;
        return run(a+1,n*1000,0);
    }
    if(!strcmp(NX_NAME,"watch")){
        int delay=2,count=-1;
        while(*a && (!strcmp(*a,"-n") || !strcmp(*a,"-t") || !strcmp(*a,"-c"))){
            char *opt=*a++;
            if(opt[1]=='t') continue;
            int n=positive(*a++);
            if(n<1) return 2;
            if(opt[1]=='n') delay=n; else count=n;
        }
        if(!*a) return 2;
        for(;;){
            if(isatty(1)) write(1,"\033[H\033[2J",7);
            int rc=run(a,0,0);
            if(rc==127 || count==1) return rc;
            if(count>0) count--;
            sleep((unsigned)delay);
        }
    }
    if(!strcmp(NX_NAME,"nohup")){
        /* No Unix SIGHUP exists here. Keep the Nixspan job lifetime. */
        if(isatty(0)) close(0);
        if(isatty(1)){
            int fd=open("nohup.out",O_CREAT|O_APPEND|O_WRONLY,0600);
            if(fd<0 || dup2(fd,1)<0) return 1;
            if(fd!=1) close(fd);
        }
        if(isatty(2) && dup2(1,2)<0) return 1;
    }
    return run(a,0,!strcmp(NX_NAME,"time"));
}
