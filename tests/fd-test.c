#ifdef NATIVE
#include "internal.h"
API NtCreateEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,ULONG,BOOLEAN);
#else
extern char **environ;
#endif
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include "metrics.h"
#include "nsh/jobs.h"
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)

static Samples samples;

static int collect(pid_t pid)
{
    int status;
    if(pid<=0 || waitpid(pid,&status,0)!=pid || !WIFEXITED(status)) return 125;
    return WEXITSTATUS(status);
}

static int launch(int fd,int keep)
{
    pid_t pid=fork();
    if(!pid){
        if(dup2(fd,14)!=14 || dup2(fd,15)!=15 || close(fd) ||
           fcntl(15,F_SETFD,FD_CLOEXEC) || (!keep && fcntl(14,F_SETFD,FD_CLOEXEC))) _exit(123);
        char *args[]={"target.exe",keep?"keep":"drop",NULL};
        execve("./bin/target.exe",args,environ);
        _exit(127);
    }
    return collect(pid);
}

static int check_bytes(const char *name,const char *expected)
{
    int fd=open(name,O_RDONLY);
    CHECK(fd>=0);
    char buf[16];
    ssize_t n=read(fd,buf,sizeof buf);
    CHECK(n>=0 && n<(ssize_t)sizeof buf && !close(fd));
    for(ssize_t i=0;i<n;i++) CHECK(expected[i] && buf[i]==expected[i]);
    CHECK(!expected[n]);
    return 0;
}

static Job job={
    {"./bin/target.exe","filter",NULL},
    {{0,0,0,"data"},{1,0,0,"out"},{2,1,0,"err"}},3
};

static Job chain[3]={
    {{"./bin/target.exe","generate",NULL},{{0}},0},
    {{"./bin/target.exe","copy",NULL},{{0}},0},
    {{"./bin/target.exe","sink",NULL},{{0}},0}
};

static int pump(char mode)
{
    static char block[1024];
    if(mode=='g'){
        for(int i=0;i<64;i++){
            block[0]=(char)i;
            CHECK(write(1,block,sizeof block)==sizeof block);
        }
    }else{
        size_t total=0;
        for(;;){
            ssize_t n=read(0,block,sizeof block);
            CHECK(n>=0);
            if(!n) break;
            for(ssize_t j=0;j<n;j++,total++)
                CHECK(block[j]==(total%1024?0:(char)(total/1024)));
            if(mode=='c') CHECK(write(1,block,(size_t)n)==n);
        }
        CHECK(total==65536);
    }
    return 0;
}

int main(int argc,char **argv)
{
    if(argc==2 && (argv[1][0]=='g' || argv[1][0]=='c' || argv[1][0]=='s'))
        return pump(argv[1][0]);
    if(argc==2 && argv[1][0]=='f'){
        char buf[3];
        CHECK(read(0,buf,3)==3 && write(1,buf,3)==3 && write(2,"!",1)==1);
        return 0;
    }
    if(argc==2){
        CHECK(fcntl(15,F_GETFD)<0 && errno==EBADF);
        if(argv[1][0]=='k'){
            char b;
            CHECK(fcntl(14,F_GETFD)==0 && read(14,&b,1)==1 && b=='a');
        }else CHECK(fcntl(14,F_GETFD)<0 && errno==EBADF);
        return 0;
    }
    int fd=open("data",O_RDWR|O_CREAT|O_EXCL,0600);
    CHECK(fd>=0 && write(fd,"abc",3)==3 && lseek(fd,0,SEEK_SET)==0);
    int copy=dup(fd);
    char c;
    CHECK(copy>=0 && read(copy,&c,1)==1 && c=='a');
    CHECK(dup2(-1,copy)<0 && errno==EBADF);
    CHECK(dup2(copy,copy)==copy && read(fd,&c,1)==1 && c=='b');
    CHECK(!close(copy));
    int ends[2];
    CHECK(!pipe(ends) && dup2(fd,ends[1])==ends[1]);
    CHECK(read(ends[0],&c,1)==0 && read(ends[1],&c,1)==1 && c=='c');
    CHECK(!close(ends[0]) && !close(ends[1]));
    CHECK((fcntl(fd,F_GETFL)&O_ACCMODE)==O_RDWR);
    CHECK(!fcntl(fd,F_SETFD,FD_CLOEXEC) && dup2(fd,fd)==fd && fcntl(fd,F_GETFD)==FD_CLOEXEC);
    copy=fcntl(fd,F_DUPFD,10);
    CHECK(copy>=10 && !fcntl(copy,F_GETFD) && !close(copy));
    copy=fcntl(fd,F_DUPFD_CLOEXEC,10);
    CHECK(copy>=10 && fcntl(copy,F_GETFD)==FD_CLOEXEC);
    CHECK(dup2(fd,copy)==copy && !fcntl(copy,F_GETFD) && !close(copy));
    CHECK(!fcntl(fd,F_SETFD,0));
    copy=open("data",O_RDONLY|O_CLOEXEC);
    CHECK(copy>=0 && fcntl(copy,F_GETFD)==FD_CLOEXEC && !close(copy));
#ifdef NATIVE
    HANDLE sentinel;
    CHECK(NtCreateEvent(&sentinel,SYNCHRONIZE,NULL,0,FALSE)>=0);
    CHECK(!rt_inherit(sentinel,TRUE));
    CHECK(execve("./bin/target.exe",argv,environ)<0 && errno==EACCES);
    CHECK(!rt_inherit(sentinel,FALSE) && NtClose(sentinel)>=0);
#endif
    CHECK(!launch(fd,0) && lseek(fd,0,SEEK_SET)==0 && !launch(fd,1));
    CHECK(lseek(fd,0,SEEK_CUR)==1 && !close(fd));
    CHECK(!run_jobs(&job,1));
    CHECK(!check_bytes("out","abc") && !check_bytes("err","!"));
    job.redirs[1].append=1;
    CHECK(!run_jobs(&job,1) && !check_bytes("out","abcabc"));
    job.redirs[1].append=0;
    job.redirs[2].path=NULL;
    CHECK(!run_jobs(&job,1) && !check_bytes("out","abc!"));
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            chain[1].args[1]=which?"copy":"sink";
            int rc=run_jobs(chain,which?3:2);
            if(rc) return rc;
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    return publish(&samples);
}
