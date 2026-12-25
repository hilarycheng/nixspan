#ifdef NATIVE
#include "internal.h"
#include <string.h>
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

#ifdef NATIVE
/* Launched from an interactive Native Bash, outside the installed /bin. */
static int tty_reader(const char *mode)
{
    CHECK(isatty(1) && isatty(2) && !rt_clean_handles());
    CHECK(!rt_shell_image && !rt_interrupt_event);
    if(!strcmp(mode,"output")){
        CHECK(!isatty(0) && !rt_read_ready);
        return 0;
    }
    CHECK(rt_read_ready);
    PUBLIC_OBJECT_BASIC_INFORMATION info={0};
    CHECK(NtQueryObject(rt_read_ready,ObjectBasicInformation,&info,sizeof info,NULL)>=0);
    CHECK(info.GrantedAccess==(SYNCHRONIZE|1u)); /* EVENT_QUERY_STATE, no signal rights */
    if(!strcmp(mode,"alias")){
        CHECK(!isatty(0) && isatty(3) && !close(3) && !rt_read_ready);
        return 0;
    }
    CHECK(isatty(0));
    if(!strcmp(mode,"input")) return 0;
    CHECK(!strcmp(mode,"cloexec") && !fcntl(0,F_SETFD,FD_CLOEXEC));
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        if(!rt_read_ready || fcntl(0,F_GETFD)!=FD_CLOEXEC || rt_clean_handles()) _exit(123);
        char *args[]={"fd-test.exe","--tty-reader","output",NULL};
        execve("./fd-test.exe",args,environ);
        _exit(127);
    }
    CHECK(!collect(pid) && rt_read_ready && !rt_clean_handles());
    CHECK(!close(0) && !rt_read_ready);
    return 0;
}
#endif

int main(int argc,char **argv)
{
#ifdef NATIVE
    if(argc==3 && !strcmp(argv[1],"--tty-reader")) return tty_reader(argv[2]);
#endif
    if(argc==3 && argv[1][0]=='p'){
        size_t len=0;
        while(argv[2][len]) len++;
        CHECK(write(1,argv[2],len)==(ssize_t)len && write(1,"\n",1)==1);
        return 0;
    }
    if(argc==2 && argv[1][0]=='w'){
        CHECK(write(2,"warning\n",8)==8);
        return 17;
    }
    if(argc==2 && argv[1][0]=='r'){
        char buf[256];
        for(;;){
            ssize_t n=read(0,buf,sizeof buf);
            CHECK(n>=0);
            if(!n) return 0;
            CHECK(write(1,buf,(size_t)n)==n);
        }
    }
    if(argc==2 && (argv[1][0]=='g' || argv[1][0]=='c' || argv[1][0]=='s'))
        return pump(argv[1][0]);
    if(argc==2 && argv[1][0]=='f'){
        char buf[3];
        CHECK(read(0,buf,3)==3 && write(1,buf,3)==3 && write(2,"!",1)==1);
        return 0;
    }
    if(argc==2 && argv[1][0]=='n'){
        char c;
        CHECK(fcntl(15,F_GETFD)<0 && errno==EBADF);
        CHECK(fcntl(14,F_GETFD)==0 && (fcntl(14,F_GETFL)&O_ACCMODE)==O_RDWR);
        CHECK(read(14,&c,1)==0 && write(14,"n",1)==1);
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
    int device=open("/dev/null",O_RDWR|O_CLOEXEC);
    CHECK(device>=0);
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        if(dup2(device,14)!=14 || dup2(device,15)!=15 || close(device) ||
           fcntl(15,F_SETFD,FD_CLOEXEC)) _exit(123);
        char *args[]={"target.exe","null",NULL};
        execve("./bin/target.exe",args,environ);
        _exit(127);
    }
    CHECK(!close(device) && !collect(child));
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
    CHECK(!run_jobs(chain,3));
    CHECK(nsh_line("echo x |",0)==NSH_SYNTAX && nsh_line("echo > ",0)==NSH_SYNTAX);
    CHECK(nsh_line("./bin/target.exe warn 2>err",0)==17 && !check_bytes("err","warning\n"));
#ifdef NATIVE
    Resources before=resources();
#endif
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            int rc=nsh_line(which?"echo 'two words' | ./bin/target.exe relay > out":
                "./bin/target.exe print 'two words' > out",0);
            if(rc) return rc;
            uint64_t end=now_ns();
            CHECK(start && end>start);
            CHECK(!check_bytes("out","two words\n"));
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
#ifdef NATIVE
    CHECK(resources_match(before));
#endif
    return publish(&samples);
}
