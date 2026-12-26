#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)

static int raw_test(const char *action)
{
    struct termios saved,raw,current;
    CHECK(!tcgetattr(0,&saved));
    CHECK(saved.c_lflag==(ICANON|ECHO) && saved.c_iflag==ICRNL);
    int bytes;
    CHECK(ioctl(0,FIONREAD,&bytes)<0 && errno==ENOTSUP);
    raw=saved;
    raw.c_lflag&=~(ICANON|ECHO|IEXTEN);
    raw.c_iflag&=~(ICRNL|INLCR);
    raw.c_cc[VMIN]=1;
    raw.c_cc[VTIME]=1;
    CHECK(tcsetattr(0,TCSANOW,&raw)==-1 && errno==EINVAL);
    raw.c_cc[VTIME]=0;
    CHECK(tcsetattr(0,TCSAFLUSH,&raw)==-1 && errno==EINVAL);
    CHECK(!tcgetattr(0,&current) && !memcmp(&current,&saved,sizeof saved));
    CHECK(!tcsetattr(0,TCSANOW,&raw));
    if(!strcmp(action,"abandon")) _exit(17);
    CHECK(!tcgetattr(1,&current) && !memcmp(&current,&raw,sizeof raw));
    CHECK(write(1,"raw> ",5)==5);
    for(int i=0;i<32;i++){
        unsigned char c;
        if(!strcmp(action,"poll-raw")){
            struct pollfd p={0,POLLIN,0};
            CHECK(poll(&p,1,30000)==1 && p.revents==POLLIN);
            CHECK(poll(&p,1,0)==1 && p.revents==POLLIN);
            CHECK(!ioctl(0,FIONREAD,&bytes) && bytes>=1 && bytes<=4);
        }
        CHECK(read(0,&c,1)==1);
        if(c>=0xc2 && c<=0xf4)
            CHECK(!ioctl(0,FIONREAD,&bytes) && bytes==(c<0xe0?1:c<0xf0?2:3));
        const char *digits="0123456789abcdef";
        char out[]={digits[c>>4],digits[c&15],' '};
        CHECK(write(1,out,sizeof out)==sizeof out);
        if(c==13) break;
    }
    CHECK(!tcsetattr(0,TCSADRAIN,&saved));
    CHECK(!tcgetattr(0,&current) && !memcmp(&current,&saved,sizeof saved));
    CHECK(write(1,"\n",1)==1);
    return 0;
}

static int collect(pid_t child,int expected)
{
    int status;
    return waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==expected;
}

/* Read one line across three address spaces. stdout is a pipe after exec,
   descriptor 9 retains the original terminal, and 10 must disappear. */
static int after_exec(void)
{
    char bytes[2];
    struct termios mode;
    CHECK(isatty(0) && !isatty(1) && isatty(2) && isatty(9));
    CHECK(fcntl(10,F_GETFD)==-1 && errno==EBADF);
    CHECK(!tcgetattr(9,&mode) && !mode.c_lflag);
    CHECK((fcntl(9,F_GETFL)&O_ACCMODE)==O_RDWR);
    CHECK(!close(0));
    CHECK(read(9,bytes,2)==2 && !memcmp(bytes,"C\n",2));
    CHECK(write(9,"exec tty\n",9)==9);
    CHECK(!close(9));
    CHECK(open("/dev/tty",O_RDONLY)==-1 && errno==ENXIO);
    CHECK(open("/dev/tty",O_RDWR)==-1 && errno==ENXIO);
    int err=open("/dev/tty",O_WRONLY);
    CHECK(err>=0 && isatty(err) && read(err,bytes,1)<0 && errno==EBADF);
    CHECK(!close(err) && !close(2));
    CHECK(open("/dev/tty",O_WRONLY)==-1 && errno==ENXIO);
    CHECK(write(1,"out",3)==3);
    return 37;
}

static int handoff(void)
{
    struct termios saved,mode;
    char data[4];
    int f[2];
    char name[24];
    CHECK(ttyname(0) && !strncmp(ttyname(0),"/dev/pts/",9));
    memcpy(name,ttyname(0),sizeof name);
    int self=open(name,O_RDWR|O_CLOEXEC);
    CHECK(self>=0 && isatty(self) && !strcmp(ttyname(self),name) && !close(self));
    CHECK(open("/dev/pts/0",O_RDWR)<0);
    CHECK(!tcgetattr(0,&saved) && !pipe(f));
    CHECK(write(1,"type ABC> ",10)==10);
    CHECK(read(0,data,1)==1 && data[0]=='A');
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        CHECK(ttyname(0) && !strcmp(ttyname(0),name));
        CHECK(!close(f[0]) && isatty(0) && isatty(1));
        CHECK(read(0,data,1)==1 && data[0]=='B');
        int tty=openat(AT_FDCWD,"/dev/tty",O_RDWR|O_CLOEXEC);
        CHECK(tty>=0 && isatty(tty) && fcntl(tty,F_GETFD)==FD_CLOEXEC);
        CHECK(dup2(tty,9)==9 && !close(tty));
        CHECK(dup2(2,10)==10 && !fcntl(10,F_SETFD,FD_CLOEXEC));
        CHECK(dup2(f[1],1)==1 && !close(f[1]));
        mode=saved;
        mode.c_lflag=mode.c_iflag=0;
        CHECK(!tcsetattr(0,TCSANOW,&mode));
        char *args[]={"tty-test","after-exec",NULL};
        execvp(args[0],args);
        return 126;
    }
    CHECK(!close(f[1]));
    CHECK(collect(child,37));
    CHECK(read(f[0],data,sizeof data)==3 && !memcmp(data,"out",3));
    CHECK(read(f[0],data,1)==0 && !close(f[0]));
    CHECK(!tcgetattr(0,&mode) && !mode.c_lflag);
    CHECK(!tcsetattr(0,TCSANOW,&saved));
    CHECK(write(1,"handoff OK\n",11)==11);
    return 0;
}

/* Two real utils processes, with one pipeline end redirected on each. */
static int pipeline(void)
{
    int f[2];
    CHECK(isatty(0) && !pipe(f));
    pid_t left=fork();
    CHECK(left>=0);
    if(!left){
        CHECK(dup2(f[1],1)==1 && !close(f[0]) && !close(f[1]));
        char *args[]={"echo.exe","\u9999\u6e2f fish",NULL};
        execvp(args[0],args);
        return 126;
    }
    pid_t right=fork();
    CHECK(right>=0);
    if(!right){
        CHECK(dup2(f[0],0)==0 && !close(f[0]) && !close(f[1]));
        char *args[]={"grep.exe","fish",NULL};
        execvp(args[0],args);
        return 126;
    }
    CHECK(!close(f[0]) && !close(f[1]));
    CHECK(collect(left,0) && collect(right,0));
    CHECK(write(1,"pipeline OK\n",12)==12);
    return 0;
}

static int contention(void)
{
    pid_t child=fork();
    CHECK(child>=0);
    for(int i=0;i<64;i++){
        if(child){
            struct winsize size;
            CHECK(!ioctl(0,TIOCGWINSZ,&size) && size.ws_col && size.ws_row);
        }else{
            struct termios mode;
            CHECK(!tcgetattr(1,&mode) && (mode.c_lflag&ICANON));
        }
    }
    if(child){
        CHECK(collect(child,0));
        CHECK(write(1,"shared tty OK\n",14)==14);
    }
    return 0;
}

static int poll_test(void)
{
    int f[2];
    CHECK(!pipe(f));
    struct pollfd items[]={{f[0],POLLIN,0},{-1,POLLIN,1},{f[0],POLLIN,0}};
    CHECK(poll(NULL,1,0)==-1 && errno==EFAULT);
    CHECK(poll(items,33,0)==-1 && errno==EINVAL);
    CHECK(poll(items,3,0)==0 && !items[1].revents);
    CHECK(poll(items,3,10)==0);
    CHECK(poll(items,3,-1)==-1 && errno==ENOSYS);
    items[1].fd=f[1];
    CHECK(poll(items,3,0)==-1 && errno==ENOSYS);
    items[1].fd=-1;
    CHECK(write(f[1],"A",1)==1);
    CHECK(poll(items,3,100)==2 && items[0].revents==POLLIN && items[2].revents==POLLIN);
    int saved=dup(f[1]);
    CHECK(saved>=0 && !close(f[1]));
    char c;
    CHECK(read(f[0],&c,1)==1 && c=='A' && !poll(items,3,0));
    CHECK(!close(saved));
    CHECK(poll(items,3,100)==2 && items[0].revents==POLLHUP);
    CHECK(!read(f[0],&c,1) && !close(f[0]));
    CHECK(poll(items,3,0)==2 && items[0].revents==POLLNVAL);
    return 0;
}

static int groups(void)
{
    int ready[2],next[2];
    pid_t root=getpid();
    CHECK(getpgrp()==root && tcgetpgrp(0)==root);
    CHECK(tcgetpgrp(-1)==-1 && errno==EBADF);
    CHECK(tcsetpgrp(0,0)==-1 && errno==EINVAL);
    CHECK(tcsetpgrp(0,1)==-1 && errno==EPERM);
    CHECK(setpgid(0,0)==-1 && errno==EPERM);
    CHECK(!pipe(ready) && !pipe(next));
    CHECK(tcgetpgrp(ready[0])==-1 && errno==ENOTTY);
    pid_t child=fork();
    CHECK(child>=0);
    char b;
    if(!child){
        CHECK(!close(next[1]) && !close(ready[0]));
        CHECK(getpgrp()==root && !setpgid(0,0));
        CHECK(getpgrp()==getpid() && tcgetpgrp(0)==root);
        CHECK(tcsetpgrp(0,getpid())==-1 && errno==EPERM);
        CHECK(read(0,&b,1)==-1 && errno==EIO);
        int tty=open("/dev/tty",O_RDWR);
        CHECK(tty>=0 && read(tty,&b,1)==-1 && errno==EIO && !close(tty));
        CHECK(write(ready[1],"R",1)==1 && read(next[0],&b,1)==1);
        CHECK(tcgetpgrp(0)==getpid());
        char *args[]={"tty-test","group-exec",NULL};
        execvp(args[0],args);
        return 126;
    }
    CHECK(!close(next[0]) && !close(ready[1]));
    CHECK(read(ready[0],&b,1)==1 && b=='R');
    CHECK(getpgid(child)==child && !setpgid(child,child));
    CHECK(!tcsetpgrp(0,child) && tcgetpgrp(2)==child);
    CHECK(write(next[1],"G",1)==1 && collect(child,33));
    CHECK(getpgid(child)==-1 && errno==ESRCH);
    CHECK(!tcsetpgrp(0,root) && tcgetpgrp(0)==root);
    CHECK(!close(next[1]) && !close(ready[0]));
    CHECK(write(1,"groups OK\n",10)==10);
    return 0;
}

int main(int argc,char **argv)
{
    if(argc!=2) return 2;
    if(!strcmp(argv[1],"poll")) return poll_test();
    if(!strcmp(argv[1],"groups")) return groups();
    if(!strcmp(argv[1],"group-exec")){
        CHECK(getpgrp()==getppid() && tcgetpgrp(1)==getpgrp());
        return 33;
    }
    if(!strcmp(argv[1],"contention")) return contention();
    if(!strcmp(argv[1],"handoff")) return handoff();
    if(!strcmp(argv[1],"after-exec")) return after_exec();
    if(!strcmp(argv[1],"pipeline")) return pipeline();
    if(!strcmp(argv[1],"pipe")){
        struct termios t={0};
        CHECK(tcgetpgrp(0)==-1 && errno==ENOTTY);
        CHECK(tcgetattr(0,&t)==-1 && errno==ENOTTY);
        CHECK(tcsetattr(0,TCSANOW,&t)==-1 && errno==ENOTTY);
        CHECK(tcgetattr(-1,&t)==-1 && errno==EBADF);
        return 0;
    }
    if(!strcmp(argv[1],"raw") || !strcmp(argv[1],"poll-raw") || !strcmp(argv[1],"abandon")) return raw_test(argv[1]);
    return 2;
}
