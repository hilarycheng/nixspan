#define _CRT_SECURE_NO_WARNINGS
#include <stdlib.h>
#include <fcntl.h>
#ifndef NATIVE
extern char **environ;
#endif
#include <unistd.h>
#include <errno.h>
#ifndef NATIVE
#include <stdio.h>
#endif
#include <sys/wait.h>
#include "metrics.h"
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)
static Samples samples;
static int same(const char *a,const char *b)
{
    if(!a || !b) return 0;
    while(*a && *a==*b){a++;b++;}
    return *a==*b;
}

static int valid_args(int argc,char **argv)
{
    return argc==6 && argv[0] && !argv[6] && same(argv[1],"two words") &&
        same(argv[2],"") && same(argv[3],"a\"b") && same(argv[4],"end\\") &&
        same(argv[5],"\u6e2c\u8a66");
}

static int launch(int run,char **argv)
{
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        argv[0]="target.exe";
        if(run==2) execvp("target",argv);
        else if(run) execvp("target.exe",argv);
        else execve("./bin/target.exe",argv,environ);
#ifndef NATIVE
        int e=errno;
        fprintf(stderr,"execve errno=%d\n",e);
#endif
        _exit(127);
    }
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status));
#ifndef NATIVE
    if(WEXITSTATUS(status)!=42) fprintf(stderr,"run=%d rc=%d\n",run,WEXITSTATUS(status));
#endif
    return WEXITSTATUS(status)==42?0:WEXITSTATUS(status)+1;
}

int main(int argc,char **argv)
{
    CHECK(valid_args(argc,argv));
    if(same(argv[0],"target.exe") || same(getenv("NX_PROBE"),"path-child"))
        return same(getenv("NX_PROBE"),"path-child") && same(getenv("NX_TEST"),"one")?42:99;
    char *empty[]={NULL};
    CHECK(execve("./bin/missing.exe",argv,empty)<0 && errno==ENOENT);
#ifdef NATIVE
    char *bad[]={"MALFORMED",NULL};
    CHECK(execve("./bin/target.exe",argv,bad)<0 && errno==EINVAL);
    CHECK(execve("../target.exe",argv,empty)<0 && errno==EACCES);
#endif
    CHECK(!setenv("NX_TEST","one",1) && !setenv("NX_TEST","two",0));
    CHECK(same(getenv("NX_TEST"),"one"));
    CHECK(setenv("bad=name","x",1)<0 && errno==EINVAL);
    CHECK(!setenv("NX_EMPTY","",1) && same(getenv("NX_EMPTY"),""));
    CHECK(!unsetenv("NX_EMPTY") && !getenv("NX_EMPTY"));
    pid_t child=fork();
    CHECK(child>=0);
    if(!child) _exit(setenv("NX_TEST","child",1) || !same(getenv("NX_TEST"),"child"));
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(same(getenv("NX_TEST"),"one"));
    static char path[4096];
    CHECK(getcwd(path,sizeof path));
    size_t len=0;
    while(path[len]) ++len;
#ifdef NATIVE
    int fd=open("target.exe",O_CREAT|O_EXCL|O_WRONLY,0600);
    CHECK(fd>=0 && write(fd,"decoy",5)==5 && !close(fd));
    CHECK(!unsetenv("PATH") && execvp("target.exe",argv)<0 && errno==ENOENT);
    CHECK(!setenv("PATH",":.:bin:",1));
    CHECK(execvp("target.exe",argv)<0 && errno==EACCES);
    CHECK(!symlink("bin/target.exe","alias.exe"));
    CHECK(!setenv("PATH",path,1));
    CHECK(execvp("alias.exe",argv)<0 && errno==EACCES);
    CHECK(execvp("target.exe",argv)<0 && errno==ENOEXEC);
    CHECK(!unlink("alias.exe"));
#endif
#if defined(__MSYS__) || defined(__CYGWIN__)
    const char suffix[]="/bin:/usr/bin:/bin";
#else
    const char suffix[]="/bin";
#endif
    CHECK(len+sizeof suffix<sizeof path);
    for(size_t j=0;j<sizeof suffix;j++) path[len+j]=suffix[j];
    CHECK(!setenv("PATH",path,1) && !setenv("NX_PROBE","path-child",1));
#ifdef NATIVE
    CHECK(!launch(2,argv));
    CHECK(!unlink("target.exe"));
#endif
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            int rc=launch(which,argv);
            if(rc) return rc;
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    return publish(&samples);
}
