/* Exercise linked target behavior before a cross configure. */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <inttypes.h>
#include <langinfo.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <regex.h>
#include <search.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sync/pthread.h>
#include <sched.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/times.h>
#include <unistd.h>
#include <wctype.h>
#include <grp.h>
#include <stdlib.h>
#include <termios.h>

#define CHECK(expr) do { if(!(expr)) {fprintf(stderr,"FAIL line %d errno %d\n",__LINE__,errno);return 1;} } while(0)

_Static_assert(sizeof(wchar_t)==4 && sizeof(wint_t)==4,"Unicode ABI");
_Static_assert(WINT_MAX==WEOF && WINT_MAX>0x10ffff && WINT_MIN==0,"wint_t limits");

static jmp_buf basic;
static sigjmp_buf saved;
static volatile sig_atomic_t hits;
static void receive(int n){if(n==SIGUSR1) ++hits;}
static int handler_mask;
static void read_mask(int n)
{
    sigset_t mask;
    handler_mask=sigprocmask(SIG_SETMASK,NULL,&mask)?-1:sigismember(&mask,n);
}
static volatile sig_atomic_t notice;
static void record_user(int n){notice=n;}

static volatile sig_atomic_t child_events,reaped,exit_status;
static void child_changed(int n)
{
    if(n!=SIGCHLD) return;
    ++child_events;
    int status;
    pid_t pid=waitpid(-1,&status,WNOHANG|WUNTRACED);
    reaped=pid;
    if(pid>0) exit_status=status;
}

static int child_notifications(void)
{
    sigset_t set,original,current;
    struct sigaction on_exit={.sa_handler=child_changed},old;
    CHECK(!sigemptyset(&set) && !sigaddset(&set,SIGCHLD));
    CHECK(!sigprocmask(SIG_BLOCK,&set,&original));
    CHECK(!sigaction(SIGCHLD,&on_exit,&old));
    child_events=reaped=0;
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        if(raise(SIGSTOP)) _exit(92);
        _exit(21);
    }
    CHECK(sigsuspend(&original)<0 && errno==EINTR && child_events==1);
    CHECK(!sigprocmask(SIG_SETMASK,NULL,&current) && sigismember(&current,SIGCHLD)==1);
    CHECK(reaped==pid && WIFSTOPPED(exit_status) && WSTOPSIG(exit_status)==SIGSTOP);
    CHECK(!kill(pid,SIGCONT));
    CHECK(sigsuspend(&original)<0 && errno==EINTR && child_events==2);
    CHECK(reaped==pid && WIFEXITED(exit_status) && WEXITSTATUS(exit_status)==21);
    CHECK(waitpid(pid,NULL,WNOHANG)<0 && errno==ECHILD);
    CHECK(!sigprocmask(SIG_SETMASK,&original,NULL));
    pid=fork();
    CHECK(pid>=0);
    if(!pid) _exit(22);
    CHECK(poll(NULL,0,3000)<0 && errno==EINTR && child_events==3);
    CHECK(reaped==pid && WIFEXITED(exit_status) && WEXITSTATUS(exit_status)==22);
    CHECK(!poll(NULL,0,0) && child_events==3);
    on_exit.sa_flags=SA_NOCLDSTOP;
    CHECK(!sigaction(SIGCHLD,&on_exit,NULL));
    CHECK(!sigprocmask(SIG_BLOCK,&set,NULL));
    pid=fork();
    CHECK(pid>=0);
    if(!pid){
        if(raise(SIGSTOP)) _exit(93);
        _exit(23);
    }
    int status;
    CHECK(waitpid(pid,&status,WUNTRACED)==pid && WIFSTOPPED(status));
    CHECK(!poll(NULL,0,0) && !sigpending(&current) && !sigismember(&current,SIGCHLD));
    CHECK(!kill(pid,SIGCONT));
    for(int i=0;i<100 && !sigismember(&current,SIGCHLD);i++){
        CHECK(!poll(NULL,0,20) && !sigpending(&current));
    }
    CHECK(sigismember(&current,SIGCHLD)==1 && child_events==3);
    CHECK(!sigprocmask(SIG_SETMASK,&original,NULL) && child_events==4);
    CHECK(reaped==pid && WIFEXITED(exit_status) && WEXITSTATUS(exit_status)==23);
    CHECK(!sigaction(SIGCHLD,&old,NULL));
    return 0;
}

static int notifications;
static void notify_timer(union sigval value)
{
    __atomic_fetch_add(&notifications,value.sival_int,__ATOMIC_RELEASE);
}

static int thread_timer(void)
{
    __atomic_store_n(&notifications,0,__ATOMIC_RELEASE);
    struct sigevent event={.sigev_notify=SIGEV_THREAD,.sigev_notify_function=notify_timer,
                          .sigev_value.sival_int=7};
    timer_t timer;
    struct itimerspec arm={.it_value={30,0}},stop={0},old;
    CHECK(timer_create(CLOCK_MONOTONIC,NULL,&timer)<0 && errno==ENOTSUP);
    CHECK(!timer_create(CLOCK_MONOTONIC,&event,&timer));
    CHECK(!timer_settime(timer,0,&arm,&old) && !old.it_value.tv_sec && !old.it_value.tv_nsec);
    CHECK(!timer_settime(timer,0,&stop,&old) && old.it_value.tv_sec>0);
    CHECK(!timer_gettime(timer,&old) && !old.it_value.tv_sec && !old.it_value.tv_nsec);
    arm.it_value=(struct timespec){0,1000000000};
    CHECK(timer_settime(timer,0,&arm,NULL)<0 && errno==EINVAL);
    arm.it_value.tv_nsec=1000000;
    CHECK(!timer_settime(timer,0,&arm,NULL));
    for(int i=0;i<200 && !__atomic_load_n(&notifications,__ATOMIC_ACQUIRE);i++) usleep(5000);
    CHECK(__atomic_load_n(&notifications,__ATOMIC_ACQUIRE)==7);
    CHECK(!timer_gettime(timer,&old) && !old.it_value.tv_sec && !old.it_value.tv_nsec);
    arm.it_value.tv_sec=30;
    CHECK(!timer_settime(timer,0,&arm,NULL) && !timer_delete(timer));
    CHECK(__atomic_load_n(&notifications,__ATOMIC_ACQUIRE)==7);
    return 0;
}

static int process_ticks(void)
{
    struct timespec res;
    CHECK(clock_getres(-1,NULL)==-1 && errno==EINVAL);
    CHECK(!clock_getres(CLOCK_REALTIME,NULL) && !clock_getres(CLOCK_REALTIME,&res));
    CHECK(res.tv_sec==0 && res.tv_nsec>0 && res.tv_nsec<1000000000 && !(res.tv_nsec%100));
    CHECK(!clock_getres(CLOCK_MONOTONIC,&res) && !res.tv_sec && res.tv_nsec>0 && res.tv_nsec<1000000000);
    CHECK(CLOCKS_PER_SEC==1000000 && clock()>=0);
    struct tms before,after;
    clock_t start=times(&before);
    long rate=sysconf(_SC_CLK_TCK);
    CHECK(start>=0 && rate>0 && times(NULL)>=start);
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        struct tms cpu;
        clock_t now=times(&cpu);
        if(now<start || cpu.tms_cutime || cpu.tms_cstime) _exit(61);
        while(cpu.tms_utime+cpu.tms_stime<2){
            for(volatile int i=0;i<50000;i++){}
            now=times(&cpu);
            if(now<start || now-start>rate*5) _exit(62);
        }
        if(clock()<(cpu.tms_utime+cpu.tms_stime)*(CLOCKS_PER_SEC/rate)) _exit(63);
        _exit(0);
    }
    int status;
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(times(&after)>=start && after.tms_utime>=before.tms_utime && after.tms_stime>=before.tms_stime);
    CHECK(after.tms_cutime+after.tms_cstime>=before.tms_cutime+before.tms_cstime+2);
    return 0;
}

static int child_signals(void)
{
    CHECK(signal(SIGUSR1,record_user)==SIG_DFL && signal(SIGUSR2,record_user)==SIG_DFL);
    pid_t children[3];
    for(int i=0;i<3;i++){
        children[i]=fork();
        CHECK(children[i]>=0);
        if(!children[i]){
            if(kill(getppid(),SIGUSR1)!=-1 || errno!=ESRCH) _exit(81);
            if(i && (kill(children[0],SIGUSR2)!=-1 || errno!=ESRCH)) _exit(82);
            sigset_t empty;
            sigemptyset(&empty);
            sigset_t mask=empty;
            if(i==2 && (sigaddset(&mask,SIGUSR1) || sigprocmask(SIG_SETMASK,&mask,NULL))) _exit(85);
            int rc=i==2?pause():i?sigsuspend(&empty):poll(NULL,0,3000);
            if(rc!=-1 || errno!=EINTR) _exit(83);
            if(i==2 && (sigprocmask(SIG_SETMASK,NULL,&empty) || empty!=mask)) _exit(86);
            _exit(notice==(i?SIGUSR2:SIGUSR1)?0:84);
        }
    }
    CHECK(!kill(children[2],SIGUSR2) && !kill(children[1],SIGUSR2) && !kill(children[0],SIGUSR1));
    for(int i=0;i<3;i++){
        int status;
        CHECK(waitpid(children[i],&status,0)==children[i] && WIFEXITED(status) && !WEXITSTATUS(status));
        CHECK(kill(children[i],SIGUSR1)<0 && errno==ESRCH);
    }
    CHECK(!notice && signal(SIGUSR1,SIG_DFL)==record_user && signal(SIGUSR2,SIG_DFL)==record_user);
    return 0;
}
__attribute__((noinline)) static void jump(int value){longjmp(basic,value);}
__attribute__((noinline)) static void jump_back(void){siglongjmp(saved,19);}

static int pipe_readiness(void)
{
    int data[2],ready[2],status;
    char bytes[8192]={0};
    CHECK(!pipe(data) && !pipe(ready));
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        if(close(data[1]) || close(ready[0]) || write(ready[1],"!",1)!=1) _exit(31);
        if(read(data[0],bytes,sizeof bytes)!=1 || bytes[0]!='x') _exit(32);
        _exit(0);
    }
    CHECK(!close(data[0]) && !close(ready[1]));
    CHECK(read(ready[0],bytes,1)==1 && !close(ready[0]));
    CHECK(!poll(NULL,0,50));
    struct pollfd writer={data[1],POLLOUT,0};
    int rc=poll(&writer,1,250);
    CHECK(write(data[1],"x",1)==1 && !close(data[1]));
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(rc==1 && writer.revents==POLLOUT);
    CHECK(!pipe2(data,O_NONBLOCK));
    /* An exception set alongside stdin is common in terminal programs.
       Pipe data and EOF are readable, not exceptional. */
    fd_set rd={0},wr={0},ex={0};
    struct timeval zero={0};
    int n=(data[0]>data[1]?data[0]:data[1])+1;
    FD_SET(data[0],&rd);
    FD_SET(data[1],&wr);
    FD_SET(data[0],&ex);
    CHECK(select(n,&rd,&wr,&ex,&zero)==1);
    CHECK(!FD_ISSET(data[0],&rd) && FD_ISSET(data[1],&wr) && !FD_ISSET(data[0],&ex));
    CHECK(write(data[1],bytes,4096)==4096);
    FD_SET(data[0],&rd);
    FD_SET(data[0],&ex);
    CHECK(select(n,&rd,&wr,&ex,&zero)==1);
    CHECK(FD_ISSET(data[0],&rd) && !FD_ISSET(data[1],&wr) && !FD_ISSET(data[0],&ex));
    writer=(struct pollfd){data[1],POLLOUT,0};
    CHECK(!poll(&writer,1,0) && !writer.revents);
    CHECK(read(data[0],bytes,sizeof bytes)==4096);
    CHECK(poll(&writer,1,0)==1 && writer.revents==POLLOUT);
    memset(bytes,'x',sizeof bytes);
    CHECK(write(data[1],bytes,sizeof bytes)==4096);
    CHECK(write(data[1],bytes,sizeof bytes)<0 && errno==EAGAIN);
    CHECK(read(data[0],bytes,127)==127);
    CHECK(write(data[1],bytes,PIPE_BUF)<0 && errno==EAGAIN);
    memset(bytes,'y',sizeof bytes);
    CHECK(write(data[1],bytes,sizeof bytes)==127);
    CHECK(read(data[0],bytes,sizeof bytes)==4096);
    CHECK(bytes[0]=='x' && bytes[3968]=='x' && bytes[3969]=='y' && bytes[4095]=='y');
    struct iovec parts[]={{bytes,4096},{bytes+4096,4096}};
    CHECK(writev(data[1],parts,2)==4096 && read(data[0],bytes,sizeof bytes)==4096);
    CHECK(!close(data[1]));
    FD_SET(data[0],&rd);
    FD_SET(data[0],&ex);
    CHECK(select(n,&rd,NULL,&ex,&zero)==1 && FD_ISSET(data[0],&rd) && !FD_ISSET(data[0],&ex));
    CHECK(!close(data[0]));
    FD_SET(data[0],&ex);
    CHECK(select(n,NULL,NULL,&ex,&zero)<0 && errno==EBADF && FD_ISSET(data[0],&ex));

    child=fork();
    CHECK(child>=0);
    if(!child){poll(NULL,0,5000);_exit(1);}
    CHECK(!kill(child,SIGKILL) && waitpid(child,&status,0)==child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status)==SIGKILL);
    CHECK(kill(child,SIGKILL)<0 && errno==ESRCH);
    return 0;
}

static int socket_flags(void)
{
    int pair[2];
    CHECK(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    int copy=dup(pair[0]);
    CHECK(copy>=0 && fcntl(copy,F_GETFL)==O_RDWR);
    struct sockaddr address;
    memset(&address,0x55,sizeof address);
    socklen_t length=sizeof address;
    CHECK(!getsockname(copy,&address,&length) && length==sizeof(sa_family_t));
    CHECK(address.sa_family==AF_UNIX && address.sa_data[0]==0x55);
    length=1;
    memset(&address,0x55,sizeof address);
    CHECK(!getpeername(pair[1],&address,&length) && length==sizeof(sa_family_t));
    CHECK(((unsigned char *)&address)[1]==0x55);
    int error=-1;
    length=sizeof error;
    CHECK(!getsockopt(copy,SOL_SOCKET,SO_ERROR,&error,&length) && !error && length==sizeof error);
    CHECK(!fcntl(copy,F_SETFL,O_NONBLOCK));
    CHECK(fcntl(pair[0],F_GETFL)==(O_RDWR|O_NONBLOCK));
    CHECK(fcntl(pair[1],F_GETFL)==O_RDWR);
    char data[4096]={0};
    CHECK(recv(pair[0],data,1,0)<0 && errno==EAGAIN);
    CHECK(send(pair[1],"s",1,MSG_NOSIGNAL)==1);
    CHECK(recv(copy,data,sizeof data,0)==1 && data[0]=='s');
    struct iovec out[]={{"abc",3},{"def",3}};
    struct iovec in[]={{data,2},{data+10,9}};
    union {
        struct cmsghdr header;
        unsigned char bytes[2*CMSG_SPACE(sizeof(int))];
    } control={0};
    struct msghdr msg={.msg_iov=out,.msg_iovlen=2,.msg_control=control.bytes,
                       .msg_controllen=sizeof control};
    struct cmsghdr *first=CMSG_FIRSTHDR(&msg);
    CHECK(first==&control.header);
    first->cmsg_len=CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(first),&copy,sizeof copy);
    struct cmsghdr *second=CMSG_NXTHDR(&msg,first);
    CHECK(second && (unsigned char *)second==control.bytes+CMSG_SPACE(sizeof(int)));
    second->cmsg_len=CMSG_LEN(sizeof(int));
    CHECK(!CMSG_NXTHDR(&msg,second));
    CHECK(sendmsg(pair[1],&msg,0)<0 && errno==ENOTSUP);
    CHECK(recvmsg(copy,&msg,0)<0 && errno==EAGAIN);
    msg.msg_controllen=CMSG_SPACE(sizeof(int))+sizeof *first-1;
    CHECK(!CMSG_NXTHDR(&msg,first));
    msg.msg_controllen=sizeof control;
    first->cmsg_len=SIZE_MAX;
    CHECK(!CMSG_NXTHDR(&msg,first));
    first->cmsg_len=sizeof *first-1;
    CHECK(!CMSG_NXTHDR(&msg,first));
    msg.msg_controllen=sizeof *first-1;
    CHECK(!CMSG_FIRSTHDR(&msg));
    msg.msg_controllen=sizeof *first;
    msg.msg_control=control.bytes+1;
    CHECK(!CMSG_FIRSTHDR(&msg));
    msg.msg_control=NULL;
    CHECK(!CMSG_FIRSTHDR(&msg) && !CMSG_NXTHDR(&msg,first));
    msg.msg_control=data;
    msg.msg_controllen=0;
    CHECK(sendmsg(pair[1],&msg,MSG_NOSIGNAL)==6);
    msg.msg_iov=in;
    msg.msg_controllen=4;
    msg.msg_flags=42;
    CHECK(recvmsg(copy,&msg,0)==6 && !msg.msg_controllen && !msg.msg_flags);
    CHECK(!memcmp(data,"ab",2) && !memcmp(data+10,"cdef",4));
    msg.msg_iovlen=SIZE_MAX;
    CHECK(sendmsg(copy,&msg,0)<0 && errno==EINVAL);
    CHECK(recvmsg(copy,&msg,0)<0 && errno==EINVAL);
    int high=getdtablesize()-2;
    CHECK(high>copy && dup2(copy,high)==high && dup2(copy,high+1)==high+1);
    errno=EINTR;
    closefrom(high);
    CHECK(errno==EINTR && fcntl(high,F_GETFD)<0 && fcntl(high+1,F_GETFD)<0);
    CHECK(send(copy,data,sizeof data,0)==sizeof data);
    CHECK(send(pair[0],"s",1,0)<0 && errno==EAGAIN);
    CHECK(recv(pair[1],data,sizeof data,0)==sizeof data);
    CHECK(!fcntl(pair[0],F_SETFL,O_RDWR) && fcntl(copy,F_GETFL)==O_RDWR);
    CHECK(!close(pair[1]) && recv(copy,data,1,0)==0);
    CHECK(!close(pair[0]) && !close(copy));
    CHECK(!pipe(pair));
    CHECK(getsockname(pair[0],&address,&length)<0 && errno==ENOTSOCK);
    CHECK(getpeername(pair[1],&address,&length)<0 && errno==ENOTSOCK);
    CHECK(getsockopt(pair[0],SOL_SOCKET,SO_ERROR,&error,&length)<0 && errno==ENOTSOCK);
    CHECK(send(pair[1],"s",1,0)<0 && errno==ENOTSOCK);
    CHECK(recv(pair[0],data,1,0)<0 && errno==ENOTSOCK);
    CHECK(!fcntl(pair[0],F_SETFL,O_NONBLOCK) && !fcntl(pair[1],F_SETFL,O_NONBLOCK));
    CHECK(read(pair[0],data,1)<0 && errno==EAGAIN);
    CHECK(write(pair[0],"!",1)<0 && errno==EBADF);
    CHECK(!close(pair[0]) && !close(pair[1]));
    CHECK(pipe2(pair,O_APPEND)<0 && errno==EINVAL);
    CHECK(!pipe2(pair,O_CLOEXEC|O_NONBLOCK));
    CHECK(fcntl(pair[0],F_GETFD)==FD_CLOEXEC && fcntl(pair[1],F_GETFD)==FD_CLOEXEC);
    CHECK(fcntl(pair[0],F_GETFL)==O_NONBLOCK && fcntl(pair[1],F_GETFL)==(O_WRONLY|O_NONBLOCK));
    CHECK(read(pair[0],data,1)<0 && errno==EAGAIN);
    CHECK(write(pair[1],"!",1)==1 && read(pair[0],data,1)==1 && data[0]=='!');
    CHECK(!close(pair[0]) && !close(pair[1]));
    return 0;
}

static int addresses(void)
{
    CHECK(!strcmp(gai_strerror(EAI_FAIL),"Permanent resolver failure"));
    CHECK(!strcmp(gai_strerror(EAI_SYSTEM),"System error"));
    _Static_assert(sizeof(struct sockaddr_in)==16 && sizeof(struct sockaddr_in6)==28,"IP ABI");
    _Static_assert(sizeof(struct sockaddr_storage)==128,"socket address storage");
    CHECK(htons(0x1234)==0x3412 && ntohl(0x12345678)==0x78563412);
    CHECK(ntohs(htons(443))==443 && ntohl(htonl(INADDR_LOOPBACK))==INADDR_LOOPBACK);
    struct in_addr v4;
    struct in6_addr v6;
    char text[INET6_ADDRSTRLEN];
    CHECK(inet_pton(AF_INET,"127.0.0.1",&v4)==1 && v4.s_addr==htonl(INADDR_LOOPBACK));
    CHECK(inet_aton("127.1",&v4) && !strcmp(inet_ntoa(v4),"127.0.0.1"));
    CHECK(inet_addr("127.1")==v4.s_addr && !inet_aton("127.1x",&v4));
    CHECK(inet_aton("255.255.255.255",&v4) && v4.s_addr==INADDR_BROADCAST);
    CHECK(!inet_aton("256.1.1.1",&v4) && v4.s_addr==INADDR_BROADCAST);
    CHECK(!gethostbyname("") && h_errno==HOST_NOT_FOUND);
    struct hostent *host=gethostbyname("127.0.0.1");
    CHECK(host && host->h_addrtype==AF_INET && host->h_length==4 && !host->h_aliases[0]);
    CHECK(!strcmp(host->h_name,"127.0.0.1") && !host->h_addr_list[1] && !h_errno);
    memcpy(&v4,host->h_addr,sizeof v4);
    CHECK(v4.s_addr==htonl(INADDR_LOOPBACK));
    CHECK(!inet_pton(AF_INET,"127.1",&v4) && !inet_pton(AF_INET,"127.0.0.1:22",&v4));
    CHECK(inet_ntop(AF_INET,&v4,text,10)==text && !strcmp(text,"127.0.0.1"));
    CHECK(!inet_ntop(AF_INET,&v4,text,9) && errno==ENOSPC && !strcmp(text,"127.0.0.1"));
    CHECK(inet_pton(AF_INET6,"2001:db8::1",&v6)==1 && v6.s6_addr[15]==1);
    CHECK(!inet_pton(AF_INET6,"::1%3",&v6));
    CHECK(inet_ntop(AF_INET6,&v6,text,sizeof text)==text && !strcmp(text,"2001:db8::1"));
    CHECK(!IN6_IS_ADDR_V4MAPPED(&v6));
    CHECK(inet_pton(AF_INET6,"::ffff:7f00:1",&v6)==1 && IN6_IS_ADDR_V4MAPPED(&v6));
    v6.s6_addr[9]=1;
    CHECK(!IN6_IS_ADDR_V4MAPPED(&v6));
    CHECK(inet_pton(AF_UNSPEC,"::",&v6)==-1 && errno==EAFNOSUPPORT);
    CHECK(errno==EPFNOSUPPORT);
    int pair[2],kind=0;
    socklen_t n=sizeof kind;
    CHECK(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    CHECK(!getsockopt(pair[0],SOL_SOCKET,SO_TYPE,&kind,&n) && kind==SOCK_STREAM && n==sizeof kind);
    CHECK(!close(pair[0]) && !close(pair[1]));
    CHECK(!pipe(pair));
    CHECK(getsockopt(pair[0],SOL_SOCKET,SO_TYPE,&kind,&n)<0 && errno==ENOTSOCK);
    CHECK(!close(pair[0]) && !close(pair[1]));
    return 0;
}

static int file_ranges(void)
{
    int dir=open(".",O_DIRECTORY|O_RDONLY|O_NOCTTY);
    int a=open("range",O_RDWR|O_CREAT|O_EXCL,0600);
    CHECK(dir>=0 && a>=0 && write(a,"1234",4)==4);
    struct statvfs volume,by_fd;
    CHECK(!statvfs("range",&volume) && !fstatvfs(a,&by_fd));
    CHECK(volume.f_fsid==by_fd.f_fsid && volume.f_blocks==by_fd.f_blocks && by_fd.f_bsize);
    CHECK(!strcmp(volume.f_fstypename,by_fd.f_fstypename) && !strcmp(volume.f_mntonname,by_fd.f_mntonname));
    CHECK(!fstatvfs(dir,&by_fd) && by_fd.f_fsid==volume.f_fsid);
    CHECK(fstatvfs(-1,&by_fd)<0 && errno==EBADF);
    CHECK(fstatvfs(dir,NULL)<0 && errno==EFAULT);
    int self=openat(dir,".",O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    struct stat here,again;
    CHECK(self>=0 && self!=dir && !fstat(dir,&here) && !fstat(self,&again));
    CHECK(S_ISDIR(again.st_mode) && here.st_ino==again.st_ino);
    CHECK(!fstatat(dir,".",&again,AT_SYMLINK_NOFOLLOW) && here.st_ino==again.st_ino);
    CHECK(fstatat(a,".",&again,0)<0 && errno==ENOTDIR);
    CHECK(openat(a,".",O_DIRECTORY)<0 && errno==ENOTDIR);
    CHECK(openat(dir,"",O_DIRECTORY)<0 && errno==ENOENT);
    CHECK(openat(dir,"..",O_DIRECTORY)<0 && openat(dir,"../range",O_RDONLY)<0);
    CHECK(unlinkat(dir,".",AT_REMOVEDIR)<0);
    DIR *listing=fdopendir(self);
    CHECK(listing && readdir(listing) && !closedir(listing) && !fstat(dir,&again));
    int b=open("range",O_RDWR);
    CHECK(b>=0);
    struct flock l={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=1,.l_len=2};
    CHECK(!fcntl(a,F_SETLK,&l));
    int ready[2];
    CHECK(!pipe(ready));
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        if(fcntl(b,F_SETLK,&l)>=0 || errno!=EAGAIN) _exit(71);
        if(close(ready[0]) || write(ready[1],"R",1)!=1 || close(ready[1])) _exit(73);
        if(fcntl(b,F_SETLKW,&l)) _exit(74);
        l.l_type=F_UNLCK;
        if(fcntl(b,F_SETLKW,&l)) _exit(75);
        l.l_type=F_WRLCK;
        l.l_start=4;
        if(fcntl(b,F_SETLK,&l)) _exit(72);
        _exit(0);
    }
    int status;
    char signal;
    CHECK(!close(ready[1]) && read(ready[0],&signal,1)==1 && signal=='R' && !close(ready[0]));
    CHECK(!poll(NULL,0,25) && !waitpid(child,&status,WNOHANG));
    l.l_type=F_UNLCK;
    CHECK(!fcntl(a,F_SETLK,&l));
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    l.l_type=F_WRLCK;
    l.l_whence=SEEK_END;
    l.l_start=-1;
    l.l_len=-2;
    CHECK(!fcntl(b,F_SETLK,&l) && !close(b));
    CHECK(!fcntl(a,F_SETLK,&l) && !close(a));
    b=open("range",O_RDONLY);
    CHECK(b>=0 && fcntl(b,F_SETLK,&l)<0 && errno==EBADF);
    l.l_type=F_RDLCK;
    l.l_len=0;
    CHECK(!fcntl(b,F_SETLK,&l) && !close(b));
    struct stat st;
    CHECK(!fchmodat(dir,"range",0400,AT_SYMLINK_NOFOLLOW));
    CHECK(!fstatat(dir,"range",&st,0) && !(st.st_mode&0200));
    CHECK(!fchmodat(dir,"range",0600,0) && !stat("range",&st) && (st.st_mode&0200));
    CHECK(fchmodat(dir,"range",0400,0x8000)<0 && errno==EINVAL);
    CHECK(fchmodat(dir,"../range",0400,0)<0);
    CHECK(!fchownat(dir,"range",getuid(),getgid(),0));
    CHECK(!fchownat(dir,"range",1234,5678,AT_SYMLINK_NOFOLLOW));
    CHECK(!stat("range",&st) && st.st_uid==getuid() && st.st_gid==getgid());
    CHECK(fchownat(dir,"missing",1234,5678,0)<0 && errno==ENOENT);
    CHECK(fchownat(dir,"../range",1234,5678,0)<0);
    const struct timespec stamp[2]={{0,UTIME_OMIT},{1234567890,123456700}};
    CHECK(!utimensat(dir,"range",stamp,AT_SYMLINK_NOFOLLOW));
    CHECK(!stat("range",&st) && st.st_mtime==stamp[1].tv_sec && st.st_mtim.tv_nsec==stamp[1].tv_nsec);
    CHECK(utimensat(dir,"../range",stamp,0)<0);
    CHECK(!mkdirat(dir,"dest",0700));
    int dest=openat(dir,"dest",O_DIRECTORY|O_NOFOLLOW);
    CHECK(dest>=0 && renameat(dir,"range",dest,"../escape")<0);
    CHECK(renameat(dest,"../range",dir,"escape")<0);
    CHECK(!renameat(dir,"range",dest,"renamed") && fstatat(dir,"range",&st,0)<0 && errno==ENOENT);
    CHECK(!fstatat(dest,"renamed",&st,0) && st.st_size==4 && st.st_mtime==stamp[1].tv_sec);
    CHECK(!unlinkat(dest,"renamed",0) && !close(dest) && !unlinkat(dir,"dest",AT_REMOVEDIR));
    CHECK(!close(dir));
    return 0;
}

static int file_mask(void)
{
    int dir=open(".",O_DIRECTORY);
    int fd=open("existing",O_WRONLY|O_CREAT|O_EXCL,0666);
    CHECK(dir>=0 && fd>=0 && write(fd,"x",1)==1 && !fdatasync(fd) && !close(fd));
    CHECK(fdatasync(fd)<0 && errno==EBADF);
    CHECK(umask(0222)==0077);
    struct stat st;
    fd=open("existing",O_WRONLY|O_CREAT,0666);
    CHECK(fd>=0 && !fstat(fd,&st) && (st.st_mode&S_IWUSR) && !close(fd));
    CHECK(!unlink("existing"));
    for(int i=0;i<2;i++){
        int flags=O_CREAT|O_EXCL|O_WRONLY;
        fd=i?openat(dir,"masked",flags,0666):open("masked",flags,0666);
        CHECK(fd>=0 && write(fd,"a",1)==1 && !close(fd));
        CHECK(!stat("masked",&st) && !(st.st_mode&0222));
        CHECK(open("masked",O_WRONLY)<0 && errno==EACCES);
        CHECK(!chmod("masked",0600) && !unlink("masked"));
    }
    CHECK(umask(0077)==0222 && !close(dir));
    return 0;
}

static int nofollow_create(void)
{
    const int flags=O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC;
    int fd=open("nofollow",flags,0600);
    CHECK(fd>=0 && fcntl(fd,F_GETFD)==FD_CLOEXEC);
    CHECK(write(fd,"original",8)==8 && !close(fd));
    CHECK(open("nofollow",flags|O_TRUNC,0600)<0 && errno==EEXIST);
    CHECK(!symlink("nofollow","nofollow-link"));
    CHECK(open("nofollow-link",flags,0600)<0 && errno==EEXIST);
    CHECK(open("nofollow-link",O_WRONLY|O_NOFOLLOW|O_TRUNC)<0 && errno==ELOOP);
    CHECK(!unlink("nofollow-link"));
    fd=openat(AT_FDCWD,"nofollow",O_RDWR|O_NOFOLLOW);
    char text[8];
    CHECK(fd>=0 && read(fd,text,8)==8 && !memcmp(text,"original",8) && !close(fd));
    fd=open("nofollow",O_WRONLY|O_NOFOLLOW|O_TRUNC);
    struct stat st;
    CHECK(fd>=0 && !fstat(fd,&st) && !st.st_size && !close(fd));
    CHECK(!unlink("nofollow"));
    return 0;
}

/* Only the current process. The probe has no handle to another worker. */
__declspec(dllimport) long __stdcall NtQueryInformationProcess(void *,int,void *,unsigned long,unsigned long *);
size_t rt_heap_live(void);
static int resource_counts(unsigned long *handles,unsigned long long *fds)
{
    CHECK(!NtQueryInformationProcess((void *)-1,20,handles,sizeof *handles,NULL));
    long limit=sysconf(_SC_OPEN_MAX);
    CHECK(limit>0 && limit<=64);
    *fds=0;
    for(int fd=0;fd<limit;fd++) if(fcntl(fd,F_GETFD)>=0) *fds|=1ULL<<fd;
    return 0;
}

static int initializers,destructors;
static void initialize_once(void){initializers++;}
static void cleanup_local(void *value){if(value) destructors++;}

static int sync_primitives(void)
{
    static pthread_once_t once=PTHREAD_ONCE_INIT;
    pthread_mutex_t m=PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t c=PTHREAD_COND_INITIALIZER;
    CHECK(pthread_equal(pthread_self(),pthread_self()));
    CHECK(sched_yield()==0);
    CHECK(!pthread_once(&once,initialize_once) && initializers==1);
    CHECK(pthread_cond_wait(&c,&m)==EPERM && pthread_mutex_unlock(&m)==EPERM);
    CHECK(!pthread_mutex_lock(&m) && pthread_mutex_trylock(&m)==EBUSY);
    CHECK(pthread_mutex_lock(&m)==EDEADLK && pthread_mutex_destroy(&m)==EBUSY);
    CHECK(!pthread_mutex_unlock(&m) && !pthread_mutex_trylock(&m) && !pthread_mutex_unlock(&m));
    CHECK(!pthread_cond_signal(&c) && !pthread_cond_broadcast(&c));
    CHECK(!pthread_mutex_destroy(&m) && !pthread_cond_destroy(&c));
    for(int n=0;n<256;n++){
        pthread_key_t a,b;
        CHECK(!pthread_key_create(&a,cleanup_local) && !pthread_key_create(&b,cleanup_local));
        CHECK(a!=b && !pthread_getspecific(a) && !pthread_getspecific(b));
        CHECK(!pthread_setspecific(a,&m) && !pthread_setspecific(b,&c));
        CHECK(pthread_getspecific(a)==&m && pthread_getspecific(b)==&c);
        CHECK(!pthread_setspecific(a,&c) && pthread_getspecific(a)==&c);
        CHECK(!pthread_setspecific(a,NULL) && !pthread_getspecific(a));
        CHECK(!pthread_key_delete(b) && !pthread_key_delete(a) && !destructors);
    }
    return 0;
}

static int advisory_locks(void)
{
    int a=open("advisory",O_WRONLY|O_CREAT|O_EXCL,0600);
    int b=open("advisory",O_RDONLY);
    CHECK(a>=0 && b>=0 && write(a,"X",1)==1);
    int copy=dup(a);
    CHECK(copy>=0 && !flock(a,LOCK_EX|LOCK_NB) && !flock(copy,LOCK_EX|LOCK_NB));
    CHECK(flock(b,LOCK_SH|LOCK_NB)<0 && errno==EAGAIN);
    char byte;
    CHECK(read(b,&byte,1)==1 && byte=='X');
    struct flock range={.l_type=F_RDLCK,.l_whence=SEEK_SET};
    CHECK(!fcntl(b,F_SETLK,&range));
    range.l_type=F_UNLCK;
    CHECK(!fcntl(b,F_SETLK,&range));
    CHECK(!close(a) && flock(b,LOCK_EX|LOCK_NB)<0 && errno==EAGAIN);
    CHECK(!flock(copy,LOCK_SH) && !flock(b,LOCK_SH|LOCK_NB));
    CHECK(!flock(b,LOCK_SH) && flock(copy,LOCK_EX|LOCK_NB)<0 && errno==EAGAIN);
    CHECK(!flock(b,LOCK_UN) && !flock(b,LOCK_UN) && !flock(copy,LOCK_EX|LOCK_NB));
    int ready[2],status;
    CHECK(!pipe(ready));
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        if(close(copy) || close(ready[0]) || !flock(b,LOCK_EX|LOCK_NB) || errno!=EAGAIN) _exit(91);
        if(write(ready[1],"R",1)!=1 || close(ready[1])) _exit(92);
        if(flock(b,LOCK_EX) || flock(b,LOCK_UN) || close(b)) _exit(93);
        _exit(0);
    }
    CHECK(!close(ready[1]) && read(ready[0],&byte,1)==1 && byte=='R' && !close(ready[0]));
    CHECK(!poll(NULL,0,25) && !waitpid(child,&status,WNOHANG) && !close(copy));
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(flock(b,LOCK_EX|LOCK_SH)<0 && errno==EINVAL);
    CHECK(!close(b) && flock(b,LOCK_UN)<0 && errno==EBADF && !unlink("advisory"));
    return 0;
}

static int glob_errors;
static int glob_error(const char *path,int error)
{
    if(!strcmp(path,"matches/missing") && error==ENOENT) glob_errors++;
    return 1;
}

static int glob_paths(void)
{
    CHECK(!mkdir("matches",0700) && !mkdir("matches/sub",0700));
    const char *names[]={"matches/sub/a one.cfg","matches/sub/b.cfg","matches/sub/\u6e2f.cfg",
                         "matches/sub/.hidden","matches/[example]"};
    for(size_t i=0;i<sizeof names/sizeof names[0];i++){
        int fd=open(names[i],O_CREAT|O_EXCL|O_WRONLY,0600);
        CHECK(fd>=0 && !close(fd));
    }
    glob_t paths={.gl_offs=2};
    CHECK(!glob("matches/*/*.cfg",GLOB_DOOFFS,NULL,&paths));
    char **v=paths.gl_pathv;
    CHECK(paths.gl_pathc==3 && !v[0] && !v[1] && !strcmp(v[2],names[0]) &&
          !strcmp(v[3],names[1]) && !strcmp(v[4],names[2]) && !v[5]);
    CHECK(!glob("matches/s?b/.*",GLOB_APPEND|GLOB_DOOFFS,NULL,&paths));
    CHECK(paths.gl_pathc==4 && !strcmp(paths.gl_pathv[5],names[3]) && !paths.gl_pathv[6]);
    glob_errors=0;
    CHECK(glob("matches/missing/*",GLOB_APPEND|GLOB_DOOFFS,glob_error,&paths)==GLOB_ABORTED);
    CHECK(glob_errors==1 && paths.gl_pathc==4 && !strcmp(paths.gl_pathv[2],names[0]));
    globfree(&paths);
    CHECK(!paths.gl_pathv && !paths.gl_pathc);
    CHECK(!glob("matches/\\[example\\]",0,NULL,&paths) && paths.gl_pathc==1);
    CHECK(!strcmp(paths.gl_pathv[0],names[4]));
    globfree(&paths);
    CHECK(!glob("matches/s*",GLOB_MARK,NULL,&paths) && !strcmp(paths.gl_pathv[0],"matches/sub/"));
    globfree(&paths);
    CHECK(glob("matches/sub/not*",0,NULL,&paths)==GLOB_NOMATCH && !paths.gl_pathv);
    CHECK(!glob("matches/sub/not*",GLOB_NOCHECK,NULL,&paths) && paths.gl_pathc==1);
    CHECK(!strcmp(paths.gl_pathv[0],"matches/sub/not*"));
    globfree(&paths);
    paths.gl_offs=SIZE_MAX;
    CHECK(glob("matches/sub",GLOB_DOOFFS,NULL,&paths)==GLOB_NOSPACE && !paths.gl_pathv);
    globfree(&paths);
    for(size_t i=0;i<sizeof names/sizeof names[0];i++) CHECK(!unlink(names[i]));
    CHECK(!rmdir("matches/sub") && !rmdir("matches"));
    return 0;
}

static int record_locks(void)
{
    int a=open("locks",O_CREAT|O_EXCL|O_RDWR,0600),b=open("locks",O_RDWR);
    int alias=dup(a),read_only=open("locks",O_RDONLY);
    CHECK(a>=0 && b>=0 && alias>=0 && read_only>=0);
    struct flock first={.l_type=F_RDLCK,.l_whence=SEEK_SET,.l_start=11,.l_len=2};
    struct flock second={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=15,.l_len=1};
    CHECK(!fcntl(a,F_SETLK,&first) && !fcntl(alias,F_SETLK,&first));
    CHECK(!fcntl(a,F_SETLK,&second));
    struct flock self=first;
    self.l_type=F_WRLCK;
    CHECK(!fcntl(alias,F_GETLK,&self) && self.l_type==F_UNLCK);
    struct flock q=second;
    CHECK(!fcntl(alias,F_GETLK,&q) && q.l_type==F_UNLCK);
    q=second;
    CHECK(!fcntl(read_only,F_GETLK,&q) && q.l_type==F_WRLCK && q.l_pid==-1);
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        struct flock test=first;
        test.l_type=F_WRLCK;
        if(fcntl(b,F_GETLK,&test) || test.l_type!=F_RDLCK || test.l_pid!=-1) _exit(1);
        test=second;
        test.l_type=F_RDLCK;
        if(fcntl(b,F_GETLK,&test) || test.l_type!=F_WRLCK) _exit(2);
        if(fcntl(b,F_SETLK,&second)!=-1 || errno!=EAGAIN) _exit(3);
        _exit(0);
    }
    int status;
    CHECK(waitpid(child,&status,0)==child && status==0);
    CHECK(!fcntl(b,F_SETLK,&first));
    first.l_type=F_WRLCK;
    self=first;
    CHECK(!fcntl(alias,F_GETLK,&self) && self.l_type==F_RDLCK && self.l_start==11 && self.l_len==2);
    CHECK(fcntl(alias,F_SETLK,&first)==-1 && errno==EAGAIN);
    first.l_type=F_UNLCK;
    CHECK(!fcntl(b,F_SETLK,&first));
    first.l_type=F_WRLCK;
    CHECK(fcntl(b,F_SETLK,&first)==-1 && errno==EAGAIN);
    CHECK(!close(a) && !fcntl(alias,F_SETLK,&first));
    first.l_type=F_RDLCK;
    CHECK(!fcntl(alias,F_SETLK,&first));
    q=(struct flock){.l_type=F_UNLCK,.l_whence=SEEK_SET,.l_start=12,.l_len=1};
    CHECK(!fcntl(alias,F_SETLK,&q));
    struct flock probe=q;
    probe.l_type=F_WRLCK;
    CHECK(!fcntl(b,F_GETLK,&probe) && probe.l_type==F_UNLCK);
    probe.l_start=11;
    probe.l_type=F_WRLCK;
    CHECK(!fcntl(b,F_GETLK,&probe) && probe.l_type==F_RDLCK);
    CHECK(fcntl(b,F_SETLK,&second)==-1 && errno==EAGAIN);
    q.l_start=0;
    q.l_len=0;
    CHECK(!fcntl(alias,F_SETLK,&q) && !fcntl(alias,F_SETLK,&q));
    q.l_type=F_WRLCK;
    CHECK(!fcntl(b,F_GETLK,&q) && q.l_type==F_UNLCK);
    q.l_type=F_WRLCK;
    CHECK(!fcntl(b,F_SETLK,&q) && !close(b));
    CHECK(!close(alias) && !close(read_only));
    /* Exhaust the bounded table twice. Closing the last alias must reclaim
       every slot and both kernel ranges even without explicit unlocks. */
    for(int pass=0;pass<2;pass++){
        a=open("locks",O_RDWR);
        CHECK(a>=0);
        for(int i=0;i<=128;i++){
            q=(struct flock){.l_type=F_RDLCK,.l_whence=SEEK_SET,.l_start=4*i,.l_len=3};
            int rc=fcntl(a,F_SETLK,&q);
            CHECK(i<128?rc==0:rc==-1 && errno==ENOLCK);
        }
        q=(struct flock){.l_type=F_UNLCK,.l_whence=SEEK_SET,.l_start=1,.l_len=1};
        CHECK(fcntl(a,F_SETLK,&q)==-1 && errno==ENOLCK);
        b=open("locks",O_RDWR);
        q.l_type=F_WRLCK;
        CHECK(b>=0 && !fcntl(b,F_GETLK,&q) && q.l_type==F_RDLCK);
        CHECK(!close(b) && !close(a));
    }
    CHECK(!unlink("locks"));
    return 0;
}

static int mapping_io(void)
{
    int fd=open("map-test",O_RDWR|O_CREAT|O_EXCL,0600);
    CHECK(fd>=0 && lseek(fd,8192,SEEK_SET)==8192 && write(fd,"X",1)==1);
    const int rw=PROT_READ|PROT_WRITE;
    CHECK(mmap(NULL,1,PROT_READ,MAP_PRIVATE,fd,1)==MAP_FAILED && errno==EINVAL);
    CHECK(mmap(NULL,2,rw,MAP_SHARED,fd,8192)==MAP_FAILED && errno==EINVAL);
    char *tail=mmap(NULL,21,PROT_READ,MAP_PRIVATE,fd,8192);
    CHECK(tail!=MAP_FAILED && tail[0]=='X' && !tail[1] && !tail[20]);
    CHECK(!munmap(tail,21));
    CHECK(mmap(NULL,4098,PROT_READ,MAP_PRIVATE,fd,8192)==MAP_FAILED && errno==EINVAL);
    CHECK(!ftruncate(fd,8192) && pwrite(fd,"P",1,8191)==1);
    tail=mmap(NULL,4096+32,PROT_READ,MAP_PRIVATE,fd,4096);
    CHECK(tail!=MAP_FAILED && tail[4095]=='P' && !tail[4096] && !tail[4096+31]);
    CHECK(lseek(fd,0,SEEK_CUR)==8193);
    CHECK(!mprotect(tail,4096+32,rw));
    tail[4095]='Q';
    CHECK(!munmap(tail,4096+32));
    char original;
    CHECK(pread(fd,&original,1,8191)==1 && original=='P');
    CHECK(lseek(fd,0,SEEK_END)==8192 && write(fd,"X",1)==1);
    CHECK(mmap(NULL,1,PROT_EXEC,MAP_SHARED,fd,0)==MAP_FAILED && errno==EACCES);
    char *shared=mmap(NULL,4097,rw,MAP_SHARED,fd,4096);
    CHECK(shared!=MAP_FAILED && shared[4096]=='X' && !close(fd));
    fd=open("map-test",O_RDONLY);
    CHECK(fd>=0 && mmap(NULL,1,rw,MAP_SHARED,fd,0)==MAP_FAILED && errno==EACCES);
    char *reader=mmap(NULL,1,PROT_READ,MAP_SHARED,fd,8192);
    CHECK(reader!=MAP_FAILED && *reader=='X');
    CHECK(mprotect(reader,1,rw)==-1 && errno==EACCES);
    shared[4096]='Y';
    CHECK(!msync(shared+4096,1,MS_SYNC) && *reader=='Y');
    CHECK(msync((void *)((uintptr_t)shared-4096),1,MS_SYNC)==-1);
    CHECK(msync(shared,1,MS_SYNC|MS_ASYNC)==-1 && errno==EINVAL);
    CHECK(munmap(shared,4096)==-1 && errno==ENOTSUP);
    char *copy=mmap(NULL,1,rw,MAP_PRIVATE,fd,8192);
    CHECK(copy!=MAP_FAILED && *copy=='Y');
    *copy='Z';
    CHECK(!msync(copy,1,MS_SYNC) && *reader=='Y' && *copy=='Z');
    CHECK(!mprotect(copy,1,PROT_NONE) && !mprotect(copy,1,rw));
    *copy='A';
    CHECK(*reader=='Y' && !munmap(copy,1) && !munmap(reader,1) && !munmap(shared,4097));
    char saved=0;
    CHECK(lseek(fd,8192,SEEK_SET)==8192 && read(fd,&saved,1)==1 && saved=='Y');
    CHECK(!close(fd) && !unlink("map-test"));

    shared=mmap(NULL,16,rw,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    CHECK(shared!=MAP_FAILED && !*shared);
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){*shared='A';_exit(munmap(shared,16)?1:0);}
    int status;
    CHECK(waitpid(child,&status,0)==child && status==0 && *shared=='A');
    CHECK(!munmap(shared,16));
    return 0;
}

static int resource_limits(void)
{
    struct itimerval interval={{0,0},{1,0}};
    CHECK(setitimer(ITIMER_REAL,&interval,NULL)==-1 && errno==ENOTSUP);
    CHECK(setitimer(-1,&interval,NULL)==-1 && errno==EINVAL);
    CHECK(nice(1)==-1 && errno==ENOTSUP);
    struct rlimit r;
    CHECK(!getrlimit(RLIMIT_NOFILE,&r) && r.rlim_cur==(rlim_t)sysconf(_SC_OPEN_MAX));
    CHECK(r.rlim_cur==r.rlim_max && !setrlimit(RLIMIT_NOFILE,&r));
    r.rlim_cur--;
    CHECK(setrlimit(RLIMIT_NOFILE,&r)<0 && errno==ENOTSUP);
    CHECK(!getrlimit(RLIMIT_NOFILE,&r) && r.rlim_cur==r.rlim_max);
    CHECK(!getrlimit(RLIMIT_FSIZE,&r) && r.rlim_cur==RLIM_INFINITY && r.rlim_max==r.rlim_cur);
    CHECK(!getrlimit(RLIMIT_NPROC,&r) && r.rlim_cur && r.rlim_max==r.rlim_cur);
    CHECK(!setrlimit(RLIMIT_NPROC,&r));
    CHECK(getrlimit(-1,&r)<0 && errno==ENOTSUP);
    CHECK(getrlimit(RLIMIT_NOFILE,NULL)<0 && errno==EFAULT);
    return 0;
}

static int replace_open_file(void)
{
    int dir=open(".",O_DIRECTORY);
    int old=open("replace-dst",O_CREAT|O_EXCL|O_RDWR,0600);
    int src=open("replace-src",O_CREAT|O_EXCL|O_RDWR,0600);
    CHECK(dir>=0 && old>=0 && src>=0);
    CHECK(write(old,"old",3)==3 && write(src,"new",3)==3);
    CHECK(!renameat(dir,"replace-src",dir,"replace-dst"));
    CHECK(access("replace-src",F_OK)<0 && errno==ENOENT);
    int now=open("replace-dst",O_RDONLY);
    char buf[3];
    CHECK(now>=0 && read(now,buf,3)==3 && !memcmp(buf,"new",3));
    CHECK(lseek(old,0,SEEK_SET)==0 && read(old,buf,3)==3 && !memcmp(buf,"old",3));
    CHECK(write(src,"+",1)==1 && read(now,buf,1)==1 && buf[0]=='+');
    CHECK(!close(now) && !close(old) && !close(src) && !close(dir));
    CHECK(!unlink("replace-dst"));
    return 0;
}

static int relative_rename(void)
{
    CHECK(!mkdir("base",0700) && !mkdir("base/sub",0700));
    int dir=open("base",O_DIRECTORY|O_CLOEXEC);
    CHECK(dir>=0 && !rename("base","moved"));
    int src=openat(dir,"./sub//./source",O_CREAT|O_EXCL|O_RDWR,0600);
    CHECK(src>=0 && write(src,"test",4)==4);
    CHECK(!faccessat(dir,"sub/./source",R_OK|W_OK,AT_EACCESS));
    CHECK(faccessat(src,"source",R_OK,0)==-1 && errno==ENOTDIR);
    CHECK(faccessat(dir,"./missing",R_OK,0)==-1 && errno==ENOENT);
    CHECK(faccessat(dir,"../source",R_OK,0)==-1);
    CHECK(renameat(dir,"sub/source",dir,"sub/../escape")==-1);
    CHECK(renameat(dir,"sub/source",dir,"/../escape")==-1);
    CHECK(renameat(dir,"sub/source",dir,"sub/./")==-1);
    CHECK(!renameat(dir,"./sub//source",dir,"sub/./result"));
    struct stat a,b;
    CHECK(!fstat(src,&a) && !stat("moved/sub/result",&b) && a.st_ino==b.st_ino && b.st_size==4);
    CHECK(!close(src) && !unlinkat(dir,"./sub//result",0));
    CHECK(!close(dir) && !rmdir("moved/sub") && !rmdir("moved"));
    return 0;
}

static int partial_unlock(void)
{
    int fd=open("partial",O_CREAT|O_EXCL|O_RDWR,0600),alias=dup(fd);
    int other=open("partial",O_RDWR);
    CHECK(fd>=0 && alias>=0 && other>=0);
    for(int i=0;i<2;i++){
        struct flock whole={.l_type=i?F_WRLCK:F_RDLCK,.l_whence=SEEK_SET,.l_start=2,.l_len=9};
        CHECK(!fcntl(fd,F_SETLK,&whole));
        struct flock gap={.l_type=F_UNLCK,.l_whence=SEEK_SET,.l_start=8,.l_len=-3};
        CHECK(!fcntl(alias,F_SETLK,&gap));
        gap.l_type=F_WRLCK;
        CHECK(!fcntl(other,F_SETLK,&gap));
        struct flock query=whole;
        query.l_type=F_RDLCK;
        CHECK(!fcntl(alias,F_GETLK,&query) && query.l_type==F_WRLCK);
        /* Conflict in the middle must preserve both original tails. */
        whole.l_type=F_WRLCK;
        CHECK(fcntl(alias,F_SETLK,&whole)==-1 && errno==EAGAIN);
        for(int pos=4;pos<=8;pos+=4){
            struct flock part={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_start=pos,.l_len=1};
            CHECK(fcntl(other,F_SETLK,&part)==-1 && errno==EAGAIN);
        }
        gap.l_type=F_UNLCK;
        CHECK(!fcntl(other,F_SETLK,&gap) && !fcntl(alias,F_SETLK,&whole));
        whole.l_type=F_UNLCK;
        CHECK(!fcntl(alias,F_SETLK,&whole));
        whole.l_type=F_WRLCK;
        CHECK(!fcntl(other,F_SETLK,&whole));
        whole.l_type=F_UNLCK;
        CHECK(!fcntl(other,F_SETLK,&whole));
    }
    CHECK(!close(fd) && !close(alias) && !close(other) && !unlink("partial"));
    return 0;
}

static int fork_pending(void)
{
    sigset_t set,old,pending;
    struct sigaction saved,act={.sa_handler=record_user};
    CHECK(!sigaction(SIGUSR1,&act,&saved));
    CHECK(!sigemptyset(&set) && !sigaddset(&set,SIGUSR1) && !sigprocmask(SIG_BLOCK,&set,&old));
    CHECK(!raise(SIGUSR1));
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        sigset_t mask;
        if(sigprocmask(SIG_SETMASK,NULL,&mask) || !sigismember(&mask,SIGUSR1)) _exit(81);
        if(sigpending(&pending) || sigismember(&pending,SIGUSR1)) _exit(82);
        _exit(0);
    }
    int status;
    CHECK(waitpid(pid,&status,0)==pid);
    CHECK(!sigpending(&pending) && sigismember(&pending,SIGUSR1)==1);
    CHECK(!sigprocmask(SIG_SETMASK,&old,NULL) && !sigaction(SIGUSR1,&saved,NULL));
    CHECK(WIFEXITED(status) && !WEXITSTATUS(status));
    return 0;
}

static int signal_status(void)
{
    int status;
    for(int i=0;i<3;i++){
        pid_t pid=fork();
        CHECK(pid>=0);
        if(!pid){
            if(!i) _exit(128+SIGTERM);
            if(i==2){
                char *args[]={"probe.exe","--term",NULL};
                execve("./probe.exe",args,environ);
                _exit(86);
            }
            raise(SIGTERM);
            _exit(85);
        }
        CHECK(waitpid(pid,&status,0)==pid);
        if(!i) CHECK(WIFEXITED(status) && WEXITSTATUS(status)==128+SIGTERM);
        else CHECK(WIFSIGNALED(status) && WTERMSIG(status)==SIGTERM);
        CHECK(waitpid(pid,&status,WNOHANG)==-1 && errno==ECHILD);
    }
    return 0;
}

static int broken_pipe(void)
{
    int pair[2],status;
    CHECK(!pipe2(pair,O_CLOEXEC) && !close(pair[0]));
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        if(signal(SIGPIPE,SIG_DFL)==SIG_ERR) _exit(82);
        write(pair[1],"!",1);
        _exit(83);
    }
    CHECK(waitpid(pid,&status,0)==pid);
    struct sigaction saved,act={.sa_handler=record_user};
    CHECK(!sigaction(SIGPIPE,&act,&saved));
    notice=0;
    CHECK(write(pair[1],"",0)==0 && !notice);
    sigset_t mask,old,pending;
    CHECK(!sigemptyset(&mask) && !sigaddset(&mask,SIGPIPE) && !sigprocmask(SIG_BLOCK,&mask,&old));
    CHECK(write(pair[1],"!",1)==-1 && errno==EPIPE && !notice);
    CHECK(!sigpending(&pending) && sigismember(&pending,SIGPIPE)==1);
    CHECK(!sigprocmask(SIG_SETMASK,&old,NULL) && notice==SIGPIPE);
    notice=0;
    CHECK(write(pair[1],"!",1)==-1 && errno==EPIPE && notice==SIGPIPE);
    CHECK(signal(SIGPIPE,SIG_IGN)!=SIG_ERR);
    notice=0;
    CHECK(write(pair[1],"!",1)==-1 && errno==EPIPE && !notice);
    CHECK(!close(pair[1]) && !sigaction(SIGPIPE,&saved,NULL));
    CHECK(WIFSIGNALED(status) && WTERMSIG(status)==SIGPIPE);
    return 0;
}

static int readonly_descriptor(int fd)
{
    struct flock wr={.l_type=F_WRLCK,.l_whence=SEEK_SET};
    CHECK((fcntl(fd,F_GETFL)&O_ACCMODE)==O_RDONLY);
    CHECK(write(fd,"!",1)==-1 && errno==EBADF);
    CHECK(ftruncate(fd,0)==-1 && errno==EBADF);
    CHECK(fcntl(fd,F_SETLK,&wr)==-1 && errno==EBADF);
    return 0;
}

static int exec_descriptors(void)
{
    int pair[2],status;
    int fd=open("read-only",O_WRONLY|O_CREAT|O_EXCL,0600);
    CHECK(fd>=0 && write(fd,"R",1)==1 && !close(fd));
    fd=open("read-only",O_RDONLY|O_CLOEXEC);
    CHECK(fd>=0);
    CHECK(!pipe2(pair,O_CLOEXEC));
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        if(fcntl(pair[1],F_GETFD)!=FD_CLOEXEC || dup2(pair[1],14)!=14 ||
           fcntl(14,F_GETFD) || fcntl(14,F_DUPFD_CLOEXEC,15)!=15 ||
           dup2(15,15)!=15 || fcntl(15,F_GETFD)!=FD_CLOEXEC) _exit(84);
        if(readonly_descriptor(fd) || dup2(fd,16)!=16) _exit(86);
        char *args[]={"probe.exe","--check-fds",NULL};
        execve("./probe.exe",args,environ);
        _exit(85);
    }
    CHECK(!close(pair[1]));
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==37);
    char c;
    CHECK(read(pair[0],&c,1)==1 && c=='X' && read(pair[0],&c,1)==0 && !close(pair[0]));
    CHECK(read(fd,&c,1)==1 && c=='R' && !close(fd) && !unlink("read-only"));
    return 0;
}

static int spawn_descriptors(void)
{
    int pair[2],status;
    int fd=open("spawn-input",O_RDONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    CHECK(fd>=0 && !pipe2(pair,O_CLOEXEC));
    posix_spawnattr_t attr;
    posix_spawn_file_actions_t actions;
    CHECK(!posix_spawnattr_init(&attr) && !posix_spawn_file_actions_init(&actions));
    CHECK(posix_spawnattr_setflags(&attr,1)==EINVAL);
    CHECK(!posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETSIGDEF|POSIX_SPAWN_SETSIGMASK));
    CHECK(posix_spawn_file_actions_adddup2(&actions,fd,-1)==EBADF);
    CHECK(!posix_spawn_file_actions_adddup2(&actions,pair[1],15));
    CHECK(!posix_spawn_file_actions_adddup2(&actions,15,14));
    CHECK(!posix_spawn_file_actions_addclose(&actions,15));
    CHECK(!posix_spawn_file_actions_adddup2(&actions,fd,16));
    char *args[]={"probe.exe","--check-fds",NULL};
    pid_t pid;
    CHECK(!posix_spawn(&pid,"./probe.exe",&actions,&attr,args,environ));
    CHECK(fcntl(pair[1],F_GETFD)==FD_CLOEXEC && !close(pair[1]));
    CHECK(fcntl(14,F_GETFD)==-1 && errno==EBADF);
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==37);
    char c;
    CHECK(read(pair[0],&c,1)==1 && c=='X' && !read(pair[0],&c,1) && !close(pair[0]));
    CHECK(!posix_spawn_file_actions_adddup2(&actions,15,17));
    CHECK(posix_spawn(&pid,"./probe.exe",&actions,&attr,args,environ)==EBADF);
    CHECK(!posix_spawn_file_actions_destroy(&actions) && !posix_spawnattr_destroy(&attr));
    CHECK(!close(fd) && !unlink("spawn-input"));
    return 0;
}

typedef struct { char home[4096],sub[4096]; } DirectoryPair;

static void *directory_reader(void *arg)
{
    const DirectoryPair *pair=arg;
    for(int i=0;i<256;i++){
        char path[4096];
        struct stat st;
        if(!getcwd(path,sizeof path) || (strcmp(path,pair->home) && strcmp(path,pair->sub)) ||
           stat(".",&st) || !S_ISDIR(st.st_mode) || access(pair->home,F_OK)) return arg;
    }
    return NULL;
}

static int concurrent_paths(void)
{
    DirectoryPair pair;
    CHECK(getcwd(pair.home,sizeof pair.home));
    CHECK(!mkdir("cwd-test",0700) && !chdir("cwd-test"));
    CHECK(getcwd(pair.sub,sizeof pair.sub) && !chdir(pair.home));
    pthread_t readers[3];
    for(int i=0;i<3;i++) CHECK(!pthread_create(&readers[i],NULL,directory_reader,&pair));
    for(int i=0;i<100;i++) CHECK(!chdir("cwd-test") && !chdir(pair.home));
    for(int i=0;i<3;i++){
        void *error=&pair;
        CHECK(!pthread_join(readers[i],&error) && !error);
    }
    CHECK(!rmdir("cwd-test"));
    return 0;
}

static int repeated_io(void)
{
    unsigned long before,after;
    unsigned long long fds,remaining;
    /* Establish the process's lazy cwd anchor before measuring ownership. */
    char cwd[4096];
    CHECK(getcwd(cwd,sizeof cwd)==cwd);
    CHECK(!resource_counts(&before,&fds));
    size_t live=rt_heap_live();
    for(int i=0;i<4;i++){
        CHECK(!relative_rename() && !partial_unlock());
        CHECK(!fork_pending() && !signal_status() && !broken_pipe() && !exec_descriptors());
        CHECK(!resource_limits() && !replace_open_file());
        CHECK(!file_ranges() && !file_mask() && !nofollow_create() && !child_signals() && !process_ticks());
        CHECK(!thread_timer());
        CHECK(!child_notifications() && !pipe_readiness() && !socket_flags() && !glob_paths() && !advisory_locks());
        CHECK(!sync_primitives() && !mapping_io() && !record_locks());
        CHECK(!resource_counts(&after,&remaining));
        CHECK(before==after && fds==remaining && live==rt_heap_live());
    }
    return 0;
}

static int wide(void)
{
    CHECK(MB_CUR_MAX==1 && !iswalpha(0x9999));
    CHECK(!strcmp(nl_langinfo(CODESET),"ANSI_X3.4-1968") && !*nl_langinfo(-1));
    CHECK(!strcmp(localeconv()->decimal_point,".") && localeconv()->frac_digits==CHAR_MAX);
    CHECK(!strcmp(nl_langinfo(MON_12),"December") && !strcmp(nl_langinfo(ABDAY_1),"Sun"));
    CHECK(!setlocale(LC_CTYPE,"unknown") && MB_CUR_MAX==1);
    CHECK(setlocale(LC_ALL,"C.UTF-8") && MB_CUR_MAX==4);
    CHECK(!strcmp(nl_langinfo(CODESET),"UTF-8") && btowc('a')=='a');
    CHECK(btowc(EOF)==WEOF && btowc(0xf0)==WEOF && wctob(0x9999)==EOF);
    int made_tmp=!mkdir("tmp",0700);
    CHECK(made_tmp || errno==EEXIST);
    FILE *fp=tmpfile();
    CHECK(fp && putwc(0x9999,fp)==0x9999 && fputwc(0x6e2f,fp)==0x6e2f);
    CHECK(fputws(L"x",fp)>=0);
    CHECK(!fseek(fp,0,SEEK_SET) && getwc(fp)==0x9999 && fgetwc(fp)==0x6e2f);
    CHECK(getwc(fp)=='x' && getwc(fp)==WEOF && !fclose(fp));
    wchar_t *duplicate=wcsdup(L"directory");
    CHECK(duplicate && !wcscmp(duplicate,L"directory"));
    CHECK(wcspbrk(duplicate,L"re")==duplicate+2 && !wcspbrk(duplicate,L"z"));
    free(duplicate);
    if(made_tmp) CHECK(!rmdir("tmp"));
    CHECK(wcwidth(0x9999)==2 && wcwidth(0x6e2f)==2 && wcwidth(0x301)==0);
    CHECK(wcwidth(0)==0 && wcwidth(27)==-1 && wcwidth(0xd800)==-1);
    const wchar_t label[]={0x9999,0x6e2f,'e',0x301,0,27};
    CHECK(wcswidth(label,0)==0 && wcswidth(label,1)==2 && wcswidth(label,4)==5);
    CHECK(wcswidth(label,(size_t)-1)==5 && wcswidth(label+5,1)<0);
    const wchar_t invalid_label[]={'A',0xd800};
    CHECK(wcswidth(invalid_label,1)==1 && wcswidth(invalid_label,2)<0);
    CHECK(iswctype(0x9999,wctype("alpha")) && !iswalpha(WEOF) && !wctype("unknown"));
    CHECK(towlower(0xc0)==0xe0 && towupper(0xe0)==0xc0);
    mbstate_t state={0};
    wchar_t wc;
    CHECK(mbrtowc(&wc,"\xe9",1,&state)==(size_t)-2 && !mbsinit(&state));
    CHECK(mbrtowc(&wc,"\xa6\x99",2,&state)==2 && wc==0x9999 && mbsinit(&state));
    const char *bad[]={"\xc0\x80","\xe0\x9f","\xed\xa0","\xf0\x80","\xf4\x90","\xf5","\xe2\x80"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++){
        errno=0;
        CHECK(mbrtowc(&wc,bad[i],strlen(bad[i])+1,&state)==(size_t)-1);
        CHECK(errno==EILSEQ && mbsinit(&state));
    }
    const char *p="\xe9\xa6\x99\xe6\xb8\xaf";
    wchar_t out[3]={0,0,1};
    CHECK(mbsrtowcs(NULL,&p,0,&state)==2 && p);
    CHECK(mbsrtowcs(out,&p,2,&state)==2 && !*p && out[2]==1);
    CHECK(mbsrtowcs(out+2,&p,1,&state)==0 && !p && !out[2]);
    const wchar_t *q=out;
    char bytes[5]={1,1,1,1,1};
    CHECK(wcsrtombs(bytes,&q,2,&state)==0 && q==out && bytes[0]==1);
    CHECK(wcsrtombs(bytes,&q,4,&state)==3 && q==out+1 && bytes[3]==1);
    CHECK(wcrtomb(bytes,0xd800,&state)==(size_t)-1 && errno==EILSEQ);
    CHECK(wcrtomb(bytes,0x110000,&state)==(size_t)-1 && errno==EILSEQ);
    for(unsigned c=0;c<=0x10ffff;c++){
        if(c>=0xd800 && c<=0xdfff) continue;
        size_t n=wcrtomb(bytes,(wchar_t)c,&state);
        CHECK(n>0 && n<=4 && bytes[4]==1);
        CHECK(mbrtowc(&wc,bytes,n,&state)==(c?n:0) && (unsigned)wc==c);
    }
    CHECK(setlocale(LC_ALL,"C") && MB_CUR_MAX==1);
    puts("PASS UTF-8 scalar round trips, invalid sequences, bounds and widths");
    return 0;
}

static int patterns(void)
{
    for(int i=0;i<2;i++){
        int flags=REG_EXTENDED|(i?REG_NOSUB:0);
        regex_t re;
        regmatch_t m;
        CHECK(!regcomp(&re,"^foo$",flags|REG_NEWLINE));
        CHECK(!regexec(&re,"a\nfoo\nb",1,&m,REG_NOTBOL|REG_NOTEOL));
        CHECK(i || (m.rm_so==2 && m.rm_eo==5));
        CHECK(regexec(&re,"foo",1,&m,REG_NOTBOL)==REG_NOMATCH);
        CHECK(regexec(&re,"foo",1,&m,REG_NOTEOL)==REG_NOMATCH);
        regfree(&re);
        CHECK(!regcomp(&re,"^foo$",flags));
        CHECK(regexec(&re,"a\nfoo\nb",1,&m,0)==REG_NOMATCH);
        regfree(&re);
        const char *tests[]={"a.b","a[^x]b","a\nb","a[\n]b"};
        for(int j=0;j<4;j++){
            CHECK(!regcomp(&re,tests[j],flags|REG_NEWLINE));
            CHECK(regexec(&re,"a\nb",1,&m,0)==(j<2?REG_NOMATCH:0));
            regfree(&re);
            CHECK(!regcomp(&re,tests[j],flags));
            CHECK(!regexec(&re,"a\nb",1,&m,0));
            regfree(&re);
        }
    }
    return 0;
}

static int checked_strings(void)
{
    wchar_t path[]=L"::home:/a,b",second[]=L"x:y",*left,*right;
    CHECK(wcsrchr(path,L':')==path+6 && !wcsrchr(path,L'!'));
    CHECK(wcsrchr(path,0)==path+wcslen(path));
    CHECK(!wcscmp(wcstok(path,L":",&left),L"home"));
    CHECK(!wcscmp(wcstok(second,L":",&right),L"x"));
    CHECK(!wcscmp(wcstok(NULL,L",",&left),L"/a"));
    CHECK(!wcscmp(wcstok(NULL,L":",&right),L"y") && !wcstok(NULL,L":",&right));
    CHECK(!wcscmp(wcstok(NULL,L",",&left),L"b") && !wcstok(NULL,L",",&left));
    wchar_t *end,none[]=L" +q";
    errno=0;
    CHECK(wcstol(L" -0x80000000!",&end,0)==LONG_MIN && *end=='!' && !errno);
    CHECK(wcstol(L"+2147483647",&end,10)==LONG_MAX && !*end && !errno);
    CHECK(wcstol(L"0Xz",&end,16)==0 && *end=='X');
    CHECK(wcstol(L"0779",&end,0)==63 && *end=='9');
    CHECK(wcstol(L"zZ",NULL,36)==1295 && wcstol(none,&end,10)==0 && end==none);
    CHECK(wcstol(L"21474836488888!",&end,10)==LONG_MAX && errno==ERANGE && *end=='!');
    errno=0;
    CHECK(wcstol(L"-2147483649!",&end,10)==LONG_MIN && errno==ERANGE && *end=='!');
    CHECK(wcstol(none,&end,37)==0 && errno==EINVAL && end==none);
    char token[]=",a,,b:",*next=token;
    CHECK(!strcmp(strsep(&next,","),""));
    CHECK(!strcmp(strsep(&next,","),"a"));
    CHECK(!strcmp(strsep(&next,","),""));
    CHECK(!strcmp(strsep(&next,":"),"b"));
    CHECK(!strcmp(strsep(&next,":"),"") && !strsep(&next,":"));
    char list[]="::a::b;",other[]="C:D",*a,*b;
    char paths[]="::/usr/lib::/opt/lib;";
    CHECK(!strcmp(strtok(paths,":"),"/usr/lib"));
    CHECK(!strcmp(strtok_r(list,":",&a),"a") && !strcmp(strtok_r(other,":",&b),"C"));
    CHECK(!strcmp(strtok(NULL,":;"),"/opt/lib") && !strtok(NULL,";"));
    CHECK(!strcmp(strtok_r(NULL,":;",&a),"b") && !strtok_r(NULL,";",&a));
    CHECK(!strcmp(strtok_r(NULL,":",&b),"D") && !strtok_r(NULL,":",&b));
    wchar_t wide_data[4],src[]={0x9999,0x6e2f};
    CHECK(wmemset(wide_data,42,4)==wide_data && wmemcpy(wide_data+1,src,2)==wide_data+1);
    CHECK(wide_data[0]==42 && wide_data[1]==src[0] && wide_data[2]==src[1] && wide_data[3]==42);
    char terminal[L_ctermid];
    CHECK(ctermid(terminal)==terminal && !strcmp(terminal,"/dev/tty"));
    CHECK(!strcmp(strsignal(SIGINT),"Interrupt") && !strcmp(strsignal(-1),"Unknown signal"));
    CHECK(!patterns());
    char out[6]={'?','?','?','?','?','!'};
    CHECK(mempcpy(out,"ab",2)==out+2 && !memcmp(out,"ab?",3));
    CHECK(stpcpy(out+2,"cd")==out+4 && !memcmp(out,"abcd\0!",6));
    CHECK(strcoll("abc","abd")<0 && !strcoll("same","same") && atof("2.25")==2.25);
    CHECK(strcpy(out,"a")==out && !strcmp(out,"a"));
    CHECK(strcat(out,"b")==out && !strcmp(out,"ab"));
    CHECK(strncat(out,"cdef",2)==out && !strcmp(out,"abcd") && out[5]=='!');
    CHECK(strncpy(out,"e",5)==out && !memcmp(out,"e\0\0\0\0!",6));
    CHECK(sprintf(out,"%s%d","xy",42)==4 && !strcmp(out,"xy42") && out[5]=='!');
    CHECK((sprintf)(out,"%s%d","ab",23)==4 && !strcmp(out,"ab23") && out[5]=='!');
    char *formatted;
    CHECK(asprintf(&formatted,"%s%d","xy",42)==4 && !strcmp(formatted,"xy42"));
    {
        int fds[2];
        char bytes[4];
        CHECK(!pipe(fds) && dprintf(fds[1],"%s%d","xy",42)==4);
        CHECK(!close(fds[1]) && read(fds[0],bytes,sizeof bytes)==4 && !memcmp(bytes,"xy42",4));
        CHECK(!close(fds[0]) && dprintf(-1,"x")==-1 && errno==EBADF);
    }
    free(formatted);
    CHECK(asprintf(&formatted,"%s","")==0 && !*formatted);
    free(formatted);
    const char *invalid="%2147483648s";
    CHECK(asprintf(&formatted,invalid,"x")<0 && !formatted && errno==EOVERFLOW);
    wchar_t dst[3];
    CHECK(wcscpy(dst,L"xy")==dst && !wcsncmp(dst,L"xz",1) && wcscoll(dst,L"xz")<0);
    CHECK(wmemchr(dst,'y',3)==dst+1 && wctob(0x9999)==-1);
    CHECK(wcscat(dst,L"")==dst && !wcscmp(dst,L"xy"));
    dst[1]=0;
    CHECK(wcscat(dst,L"\x6e2f")==dst && !wcscmp(dst,L"x\x6e2f"));
    wchar_t word[6]={1,2,3,4,5,6};
    CHECK(wcsncpy(word,L"xy",4)==word && !wmemcmp(word,L"xy\0",4) && word[4]==5);
    CHECK(wcsncpy(word,L"abcdef",4)==word && word[4]==5 && word[5]==6);
    CHECK(wmemmove(word+1,word,4)==word+1 && !wmemcmp(word,L"aabcd",5));
    CHECK(wmemmove(word,word+1,4)==word && !wmemcmp(word,L"abcd",4));
    CHECK(wmemcmp(L"\0\x100",L"\0\xff",2)>0 && wmemcmp(L"b",L"c",0)==0);
    for(int kind=0;kind<8;kind++){
        pid_t pid=fork();
        CHECK(pid>=0);
        if(!pid){
            char tiny[2];
            if(!kind) strcpy(tiny,"ab");
            else if(kind==1) strncpy(tiny,"a",3);
            else if(kind==2){tiny[0]=0;strcat(tiny,"ab");}
            else if(kind==3) sprintf(tiny,"%s","ab");
            else if(kind==4) (sprintf)(tiny,"%s","ab");
            else if(kind==5) wcscpy(dst,L"xyz");
            else if(kind==6) wcscat(dst,L"z");
            else {dst[2]='z';wcscat(dst,L"");}
            _exit(1);
        }
        int status;
        CHECK(wait(&status)==pid && WIFEXITED(status) && WEXITSTATUS(status)==134);
    }
    puts("PASS bounded strings and eight refused overflows");
    return 0;
}

static int stopped_child(void)
{
    pid_t group=getpgrp();
    CHECK(group>0 && group==getpgid(0));
    CHECK(!killpg(0,0) && !killpg(group,0) && !kill(0,0));
    CHECK(killpg(-1,0)<0 && errno==EINVAL);
    CHECK(killpg(group,SIGSTOP)<0 && errno==ENOTSUP);
    CHECK(kill(-2147483647-1,0)<0 && errno==EINVAL);
    int status;
    CHECK(!WIFSTOPPED(0xffff));
    CHECK(raise(SIGSTOP)<0 && errno==ENOTSUP);
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid){
        if(getpgrp()!=group || raise(SIGSTOP) || raise(SIGSTOP)) _exit(12);
        _exit(37);
    }
    CHECK(getpgid(pid)==group);
    for(int n=0;n<2;n++){
        CHECK(waitpid(n?-1:pid,&status,WUNTRACED)==pid);
        CHECK(WIFSTOPPED(status) && WSTOPSIG(status)==SIGSTOP);
        CHECK(!WIFEXITED(status) && !WIFSIGNALED(status));
        CHECK(!kill(pid,0) && waitpid(pid,&status,WNOHANG|WUNTRACED)==0);
        CHECK(waitpid(pid,&status,WNOHANG)==0);
        CHECK(kill(pid,SIGSTOP)<0 && errno==ENOTSUP);
        if(!n){
            pid_t other=fork();
            CHECK(other>=0);
            if(!other) _exit(23);
            CHECK(waitpid(-1,&status,WUNTRACED)==other && WIFEXITED(status) && WEXITSTATUS(status)==23);
        }
        CHECK(!(n?killpg(group,SIGCONT):kill(pid,SIGCONT)));
    }
    CHECK(waitpid(pid,&status,WUNTRACED)==pid && WIFEXITED(status) && WEXITSTATUS(status)==37);
    CHECK(waitpid(pid,&status,WUNTRACED)<0 && errno==ECHILD);
    CHECK(kill(pid,SIGCONT)<0 && errno==ESRCH);
    CHECK(killpg(group,SIGCONT)<0 && errno==ENOTSUP);
    puts("PASS cooperative stops, WUNTRACED, WNOHANG and child/group resume");

    /* A stopped grandchild must not wait forever if its owner goes away. */
    int fds[2];
    CHECK(!pipe(fds));
    pid=fork();
    CHECK(pid>=0);
    if(!pid){
        close(fds[0]);
        pid_t grandchild=fork();
        if(grandchild<0) _exit(18);
        if(!grandchild){
            if(raise(SIGSTOP)<0 && errno==ECHILD) write(fds[1],"X",1);
            _exit(0);
        }
        if(waitpid(grandchild,&status,WUNTRACED)!=grandchild || !WIFSTOPPED(status)) _exit(19);
        _exit(0);
    }
    close(fds[1]);
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status));
    char mark;
    CHECK(read(fds[0],&mark,1)==1 && mark=='X' && !read(fds[0],&mark,1));
    CHECK(!close(fds[0]));
    puts("PASS parent exit releases a cooperative stop");
    return 0;
}

static int walked,remaining,maxdepth,invalid_tree;
static int compare_key(const void *a,const void *b)
{
    return *(const int *)a-*(const int *)b;
}
static void check_visit(const void *node,VISIT order,int depth)
{
    if(depth>maxdepth) maxdepth=depth;
    if((order==leaf || order==postorder) && **(const int *const *)node!=walked++) invalid_tree=1;
}
static void count_key(void *key)
{
    if(*(int *)key%2) invalid_tree=1;
    remaining++;
    free(key);
}
static int search_tree(void)
{
    void *root=NULL;
    for(int i=0;i<4096;i++){
        int *key=malloc(sizeof *key);
        CHECK(key);
        *key=i;
        int **node=tsearch(key,&root,compare_key);
        CHECK(node && *node==key && tsearch(&i,&root,compare_key)==node);
    }
    twalk(root,check_visit);
    CHECK(!invalid_tree && walked==4096 && maxdepth<=16);
    for(int i=1;i<4096;i+=2){
        int **node=tfind(&i,&root,compare_key);
        CHECK(node && **node==i);
        int *key=*node;
        CHECK(tdelete(&i,&root,compare_key) && !tdelete(&i,&root,compare_key));
        free(key);
    }
    for(int i=0;i<4096;i++) CHECK(!!tfind(&i,&root,compare_key)==!(i%2));
    tdestroy(root,count_key);
    CHECK(!invalid_tree && remaining==2048);
    root=NULL;
    int last=7;
    CHECK(tsearch(&last,&root,compare_key) && tdelete(&last,&root,compare_key) && !root);
    puts("PASS balanced search, removal and key ownership");
    return 0;
}

int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"--term")){
        raise(SIGTERM);
        return 87;
    }
    if(argc==2 && !strcmp(argv[1],"--check-fds")){
        CHECK(fcntl(15,F_GETFD)==-1 && errno==EBADF);
        CHECK(!readonly_descriptor(16) && !close(16));
        CHECK(!fcntl(14,F_GETFD) && write(14,"X",1)==1);
        return 37;
    }
    CHECK(argc>=1 && argv[0] && sizeof(long)==4 && sizeof(void *)==8);
    const char *program=argv[0];
    for(const char *part=program;*part;part++)
        if(*part=='/' || *part=='\\') program=part+1;
    CHECK(!strcmp(getprogname(),program));
    CHECK(!search_tree());
    volatile int steps=0;
    switch(setjmp(basic)){
    case 0: ++steps; jump(0); return 1;
    case 1: CHECK(steps==1); break;
    default: return 1;
    }
    sigset_t mask,before;
    CHECK(!sigemptyset(&mask) && !sigaddset(&mask,SIGUSR1));
    CHECK(sigaddset(&mask,-1)==-1 && errno==EINVAL);
    CHECK(sigaddset(&mask,NSIG)==-1 && errno==EINVAL);
    CHECK(signal(SIGKILL,receive)==SIG_ERR && errno==EINVAL);
    CHECK(signal(SIGUSR1,receive)==SIG_DFL);
    CHECK(!sigprocmask(SIG_BLOCK,&mask,&before));
    switch(sigsetjmp(saved,1)){
    case 0:
        CHECK(!sigprocmask(SIG_UNBLOCK,&mask,NULL));
        jump_back();
        return 1;
    case 19: break;
    default: return 1;
    }
    CHECK(!raise(SIGUSR1) && !hits);
    sigset_t queued;
    CHECK(!sigpending(&queued) && sigismember(&queued,SIGUSR1)==1);
    CHECK(!sigprocmask(SIG_SETMASK,&before,NULL) && hits==1);
    CHECK(!raise(SIGUSR1) && hits==2);
    CHECK(!sigprocmask(SIG_BLOCK,&mask,NULL) && !raise(SIGUSR1));
    CHECK(sigsuspend(&before)<0 && errno==EINTR && hits==3);
    CHECK(!sigprocmask(SIG_SETMASK,&before,NULL));
    CHECK(sigsuspend(&before)<0 && errno==ENOTSUP);
    struct sigaction child_action={.sa_handler=SIG_DFL,.sa_flags=SA_NOCLDSTOP};
    CHECK(!sigaction(SIGCHLD,&child_action,NULL));
    struct sigaction once={.sa_handler=receive,.sa_flags=SA_RESETHAND},after;
    CHECK(!sigaction(SIGUSR1,&once,NULL) && !raise(SIGUSR1) && hits==4);
    CHECK(!sigaction(SIGUSR1,NULL,&after) && after.sa_handler==SIG_DFL);
    struct sigaction mask_action={.sa_handler=read_mask};
    CHECK(!sigaction(SIGUSR1,&mask_action,NULL) && !raise(SIGUSR1) && handler_mask==1);
    mask_action.sa_flags=SA_NODEFER;
    CHECK(!sigaction(SIGUSR1,&mask_action,NULL) && !raise(SIGUSR1) && handler_mask==0);
    mask_action.sa_mask=mask;
    CHECK(!sigaction(SIGUSR1,&mask_action,NULL) && !raise(SIGUSR1) && handler_mask==1);
    CHECK(!sigaction(SIGUSR1,&after,NULL));
    unsigned char clear[5]={1,2,3,4,5};
    CHECK(memset_explicit(clear+1,0x1aa,3)==clear+1);
    CHECK(clear[0]==1 && clear[1]==0xaa && clear[2]==0xaa && clear[3]==0xaa && clear[4]==5);
    CHECK(kill(-1,0)<0 && errno==ENOTSUP);
    CHECK(!concurrent_paths() && !spawn_descriptors());
    puts("PASS concurrent path lookup and ordered spawn descriptor actions");
    CHECK(!repeated_io());
    CHECK(random()==1804289383L && random()==846930886L);
    srandom(1);
    CHECK(random()==1804289383L);
    srandom(UINT_MAX);
    long sequence[64];
    for(int i=0;i<64;i++){
        sequence[i]=random();
        CHECK(sequence[i]>=0 && sequence[i]<=2147483647L);
    }
    srandom(UINT_MAX);
    for(int i=0;i<64;i++){
        (void)rand();
        CHECK(random()==sequence[i]);
    }
    puts("PASS jump, signal mask, pending and invalid requests");
    struct stat st;
    CHECK(stat("/dev/fd/0",&st)<0 && stat("/proc/self/fd/0",&st)<0);
    CHECK(stat("/dev/stdin",&st)<0);
    char buf[4];
    CHECK(!stat("/dev/null",&st) && S_ISCHR(st.st_mode));
    CHECK(!stat("/dev/tty",&st) && S_ISCHR(st.st_mode) && st.st_rdev==3);
    CHECK(open("/dev/tty",O_DIRECTORY)<0 && errno==ENOTDIR);
    CHECK(access("/dev/tty",X_OK)<0 && errno==EACCES);
    if(!isatty(0)) CHECK(open("/dev/tty",O_RDWR)<0 && errno==ENXIO);
    int rng=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    struct stat device;
    CHECK(rng>=0 && !fstat(rng,&device) && S_ISCHR(device.st_mode));
    CHECK(read(rng,buf,sizeof buf)==sizeof buf && !close(rng));
    CHECK(open("/dev/urandom",O_WRONLY)==-1 && errno==EACCES);
    int sink=open("/dev/null",O_RDWR|O_CLOEXEC);
    CHECK(sink>=0 && write(sink,"test",4)==4 && read(sink,buf,sizeof buf)==0 && !close(sink));
    CHECK(snprintf(buf,sizeof buf,"%s","abcde")==5 && !strcmp(buf,"abc"));
    CHECK(snprintf(NULL,0,"%s","abcde")==5);
    char pointer[80];
    CHECK(snprintf(pointer,sizeof pointer,"%" PRIxPTR " %" PRIXPTR " %" PRIdPTR " %" PRIuPTR,
                   (uintptr_t)0x1abcdef90,(uintptr_t)0x1abcdef90,
                   (intptr_t)-4294967296,(uintptr_t)4294967296)>0);
    CHECK(!strcmp(pointer,"1abcdef90 1ABCDEF90 -4294967296 4294967296"));
    CHECK(snprintf(pointer,sizeof pointer,"%" PRIi64 " %" PRIo32 " %" PRIX64,
                   (int64_t)-4294967296,(uint32_t)64,(uint64_t)0xaabbccdda)>0);
    CHECK(!strcmp(pointer,"-4294967296 100 AABBCCDDA"));
    CHECK(EALREADY==103);
    char *amount=NULL;
    CHECK(asprintf(&amount,"%.2f %s",1.25,"MiB")==8 && !strcmp(amount,"1.25 MiB"));
    free(amount);
    int here=open(".",O_RDONLY|O_CLOEXEC);
    CHECK(here>=0 && fcntl(here,F_GETFD)==FD_CLOEXEC && !fchdir(here) && !close(here));
    CHECK(open(".",O_WRONLY)<0 && errno==EISDIR);
    CHECK(nixspan_open_pinned("file")<0 && errno==EACCES);
    char *cwd=getcwd(NULL,0);
    CHECK(cwd && cwd[0]=='/' && cwd[2]=='/');
    int absolute=openat(-2,cwd,O_DIRECTORY|O_CLOEXEC);
    struct stat absolute_info;
    CHECK(absolute>=0 && !fstatat(-2,cwd,&absolute_info,AT_SYMLINK_NOFOLLOW));
    CHECK(S_ISDIR(absolute_info.st_mode) && !close(absolute));
    CHECK(openat(-2,".",O_DIRECTORY)<0 && errno==EBADF);
    CHECK(fstatat(-2,".",&absolute_info,AT_SYMLINK_NOFOLLOW)<0 && errno==EBADF);
    char removal[4096];
    CHECK(snprintf(removal,sizeof removal,"%s/test-unlinkat",cwd)<sizeof removal);
    int drop=openat(-2,removal,O_WRONLY|O_CREAT|O_EXCL,0600);
    CHECK(drop>=0 && !fchmod(drop,0400) && !fstat(drop,&absolute_info));
    CHECK(!(absolute_info.st_mode&0222));
    CHECK(!fchmod(drop,0600) && !fstat(drop,&absolute_info) && (absolute_info.st_mode&0200));
    CHECK(!close(drop) && fchmod(drop,0600)<0 && errno==EBADF);
    int observe=open(removal,O_RDONLY);
    CHECK(observe>=0 && !fchmod(observe,0600));
    CHECK(observe>=0 && fchmod(observe,0400)<0 && errno==EACCES);
    CHECK(!fstat(observe,&absolute_info) && (absolute_info.st_mode&0200));
    CHECK(!close(observe) && !unlinkat(-2,removal,0));
    CHECK(access(removal,F_OK)<0 && errno==ENOENT);
    struct stat anchor,parent;
    CHECK(!stat("/",&anchor) && !lstat("/..",&parent));
    CHECK(anchor.st_dev==parent.st_dev && anchor.st_ino==parent.st_ino);
    CHECK(open("/..",O_RDONLY|O_DIRECTORY)<0 && errno==EACCES);
    CHECK(stat("/../outside",&parent)<0 && errno==EACCES);
    char *exact=getcwd(NULL,strlen(cwd)+1);
    CHECK(exact && !strcmp(cwd,exact));
    CHECK(!getcwd(NULL,strlen(cwd)) && errno==ERANGE);
    CHECK(!getcwd(buf,0) && errno==EINVAL);
    free(cwd);
    free(exact);
    CHECK(!opendir(argv[0]));
    for(int i=0;i<64;i++){
        DIR *d=opendir(".");
        CHECK(d);
        int fd=dirfd(d);
        CHECK(fd>=0 && dirfd(d)==fd && fcntl(fd,F_GETFD)==FD_CLOEXEC);
        CHECK(!fstat(fd,&st) && S_ISDIR(st.st_mode) && readdir(d));
        CHECK(!closedir(d) && fcntl(fd,F_GETFD)<0 && errno==EBADF);
    }
    DIR *d=opendir(".");
    int filled[32],n=0;
    while(n<32 && (filled[n]=open("/dev/null",O_RDONLY))>=0) ++n;
    CHECK(d && n>0 && n<32 && dirfd(d)<0 && errno==EMFILE && readdir(d));
    while(n) CHECK(!close(filled[--n]));
    CHECK(dirfd(d)>=0 && !closedir(d));
    struct timeval tv;
    CHECK(!gettimeofday(&tv,NULL) && tv.tv_sec>0 && tv.tv_usec>=0 && tv.tv_usec<1000000);
    struct timeval first={5,999999},second={2,1};
    timeradd(&first,&second,&first);
    CHECK(first.tv_sec==8 && !first.tv_usec && timercmp(&first,&second,>));
    timersub(&first,&second,&second);
    CHECK(second.tv_sec==5 && second.tv_usec==999999 && timerisset(&second));
    timerclear(&second);
    CHECK(!timerisset(&second));
    char when[27];
    when[26]='!';
    CHECK(ctime_r(&tv.tv_sec,when)==when && when[26]=='!' && strlen(when)==25);
    CHECK(!strcmp(when,ctime(&tv.tv_sec)));
    clockid_t id=CLOCK_MONOTONIC;
    struct timespec stamp;
    CHECK(!clock_gettime(id,&stamp) && stamp.tv_nsec>=0 && stamp.tv_nsec<1000000000);
    CHECK(getpagesize()==sysconf(_SC_PAGESIZE) && getpagesize()>0 && !usleep(10));
    int obsolete[2]={17,23};
    CHECK(!gettimeofday(&tv,obsolete) && tv.tv_sec>0 && obsolete[0]==17 && obsolete[1]==23);
    CHECK(labs(-12345L)==12345L);
    unsigned port;
    int offset;
    char label[8];
    long long delta;
    CHECK(sscanf("ssh:22 -31","%7[a-z]:%u%n %lld",label,&port,&offset,&delta)==3);
    CHECK(!strcmp(label,"ssh") && port==22 && offset==6 && delta==-31);
    CHECK(sscanf("ab 0xFF","%*s %x",&port)==1 && port==255);
    CHECK(sscanf("","%u",&port)==EOF && !sscanf("bad","%u",&port));
    FILE *input=fmemopen("34 local!",9,"r");
    CHECK(input && fscanf(input,"%u %5s",&port,label)==2 && port==34 && !strcmp(label,"local"));
    CHECK(fgetc(input)=='!' && ungetc('?',input)=='?');
    CHECK(fseeko(input,INT64_MIN,SEEK_CUR)<0 && errno==EOVERFLOW);
    CHECK(fgetc(input)=='?' && !fseeko(input,-1,SEEK_END) && fgetc(input)=='!' && !fclose(input));
    int made_tmp=!mkdir("tmp",0700);
    CHECK(made_tmp || errno==EEXIST);
    char template[]="tmp/edit.XXXXXX.txt";
    CHECK(mkstemps(template,-1)<0 && errno==EINVAL);
    CHECK(mkstemps(template,INT_MAX)<0 && errno==EINVAL);
    CHECK(mkstemps(template,3)<0 && errno==EINVAL);
    char nested[]="tmp/XXXXXX/file";
    CHECK(mkstemps(nested,5)<0 && errno==EINVAL);
    int scratch=mkstemps(template,4);
    CHECK(scratch>=0 && !strcmp(template+sizeof template-5,".txt"));
    CHECK(!close(scratch) && !unlink(template));
    CHECK(strcasestr(template,"EdIT.")==template+4 && !strcasestr(template,".exe"));
    FILE *large=tmpfile();
    off_t beyond=INT64_C(4294967321);
    CHECK(large && !fseeko(large,beyond,SEEK_SET) && ftello(large)==beyond);
    CHECK(ftell(large)==-1 && errno==EOVERFLOW);
    CHECK(!fseeko(large,-beyond,SEEK_CUR) && !ftello(large));
    CHECK(fwrite("read",1,4,large)==4 && !fseeko(large,0,SEEK_SET));
    CHECK(fgetc(large)=='r' && !fseeko(large,1,SEEK_CUR) && fgetc(large)=='a');
    CHECK(!fclose(large));
    for(int i=0;i<48;i++){
        FILE *temp=tmpfile();
        CHECK(temp && fcntl(fileno(temp),F_GETFD)==FD_CLOEXEC);
        CHECK(fwrite("a\0b",1,3,temp)==3 && !fseek(temp,0,SEEK_SET));
        int copy=dup(fileno(temp));
        CHECK(copy>=0 && !fclose(temp));
        char data[3];
        CHECK(read(copy,data,sizeof data)==3 && !memcmp(data,"a\0b",3) && !close(copy));
    }
    if(made_tmp) CHECK(!rmdir("tmp"));
    struct timespec tiny={0,1};
    CHECK(!nanosleep(&tiny,NULL));
    tiny.tv_nsec=-1;
    CHECK(nanosleep(&tiny,NULL)==-1 && errno==EINVAL);
    lldiv_t before_epoch=lldiv(-42949672961LL,10000000LL);
    CHECK(before_epoch.quot==-4294 && before_epoch.rem==-9672961);
    CHECK(sizeof(wchar_t)==4 && !addresses() && !wide() && !checked_strings());
    CHECK(!access(".",F_OK) && !eaccess(".",R_OK|X_OK));
    CHECK(!faccessat(AT_FDCWD,".",R_OK,AT_EACCESS|AT_SYMLINK_NOFOLLOW));
    CHECK(faccessat(AT_FDCWD,".",R_OK,0x8000)<0 && errno==EINVAL);
    CHECK(faccessat(AT_FDCWD,"..",R_OK,AT_SYMLINK_NOFOLLOW)<0 && errno==EACCES);
    CHECK(faccessat(AT_FDCWD,"nixspan-not-present",F_OK,0)<0 && errno==ENOENT);
    CHECK(access(".",8)<0 && errno==EINVAL);
    CHECK(access("..",R_OK)<0 && errno==EACCES);
    CHECK(access("nixspan-not-present",F_OK)<0 && errno==ENOENT);
    int disk=open("nonblocking",O_WRONLY|O_CREAT|O_EXCL|O_NONBLOCK,0600);
    CHECK(disk>=0 && fcntl(disk,F_GETFL)==(O_WRONLY|O_NONBLOCK));
    CHECK(write(disk,"x",1)==1 && !close(disk));
    struct timeval stamps[2]={{1600000000,1},{1600000001,1000000}};
    CHECK(utimes("nonblocking",stamps)<0 && errno==EINVAL);
    stamps[1].tv_usec=123456;
    CHECK(!utimes("nonblocking",stamps) && !stat("nonblocking",&st));
    CHECK(st.st_mtim.tv_sec==1600000001 && st.st_mtim.tv_nsec==123456000);
    disk=openat(AT_FDCWD,"nonblocking",O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    char value;
    CHECK(disk>=0 && fcntl(disk,F_GETFL)==O_NONBLOCK && read(disk,&value,1)==1 && value=='x');
    CHECK(!close(disk) && !unlink("nonblocking"));
    CHECK(open("nonblocking",O_WRONLY|O_CREAT|O_NONBLOCK|0x40000000,0600)<0 && errno==EINVAL);
    CHECK(access("nonblocking",F_OK)<0 && errno==ENOENT);
    gid_t supplementary=123;
    CHECK(getgroups(0,NULL)==0 && getgroups(1,&supplementary)==0 && supplementary==123);
    CHECK(getgroups(-1,&supplementary)<0 && errno==EINVAL);
    CHECK(setuid(0)<0 && errno==EPERM && setgid(0)<0 && errno==EPERM);
    CHECK(setgroups(0,NULL)<0 && errno==EPERM && chroot(".")<0 && errno==EPERM);
    CHECK(fchmod(0,0600)<0 && errno==ENOTSUP);
    setgrent();
    CHECK(getgrent()==getgrgid(getgid()) && !getgrent());
    endgrent();
    int ends[2];
    struct termios mode;
    CHECK(!pipe(ends) && tcgetattr(ends[0],&mode)<0 && errno==ENOTTY);
    CHECK(tcdrain(ends[1])<0 && errno==ENOTTY);
    CHECK(tcflush(ends[1],TCOFLUSH)<0 && errno==ENOTTY);
    CHECK(tcflush(ends[0],TCIOFLUSH)<0 && errno==ENOTTY);
    CHECK(tcflush(ends[0],-1)<0 && errno==EINVAL);
    CHECK(tcsendbreak(ends[1],0)<0 && errno==ENOTTY);
    CHECK(tcflow(ends[0],TCION)<0 && errno==ENOTTY);
    CHECK(!close(ends[0]) && !close(ends[1]));
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid) _exit(37);
    int status;
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==37 && status==(37<<8));
    puts("PASS file probes, snprintf, fork and wait status");
    return stopped_child();
}
