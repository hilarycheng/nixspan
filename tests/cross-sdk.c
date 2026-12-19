/* Exercise linked target behavior before a cross configure. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <unistd.h>

#define CHECK(expr) do { if(!(expr)) {fprintf(stderr,"FAIL line %d errno %d\n",__LINE__,errno);return 1;} } while(0)

static jmp_buf basic;
static sigjmp_buf saved;
static volatile sig_atomic_t hits;
static void receive(int n){if(n==SIGUSR1) ++hits;}
__attribute__((noinline)) static void jump(int value){longjmp(basic,value);}
__attribute__((noinline)) static void jump_back(void){siglongjmp(saved,19);}

int main(int argc,char **argv)
{
    CHECK(argc>=1 && argv[0] && sizeof(long)==4 && sizeof(void *)==8);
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
    CHECK(kill(-1,0)<0 && errno==ENOTSUP);
    puts("PASS jump, signal mask, pending and invalid requests");
    struct stat st;
    CHECK(stat("/dev/fd/0",&st)<0 && stat("/proc/self/fd/0",&st)<0);
    CHECK(stat("/dev/stdin",&st)<0);
    char buf[4];
    CHECK(snprintf(buf,sizeof buf,"%s","abcde")==5 && !strcmp(buf,"abc"));
    CHECK(snprintf(NULL,0,"%s","abcde")==5);
    CHECK(!getcwd(NULL,0));
    CHECK(!opendir(argv[0]));
    struct timeval tv;
    CHECK(!gettimeofday(&tv,NULL) && tv.tv_sec>0 && tv.tv_usec>=0 && tv.tv_usec<1000000);
    CHECK(sizeof(wchar_t)==4);
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid) _exit(37);
    int status;
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==37);
    puts("PASS file probes, snprintf, fork and wait status");
    return 0;
}
