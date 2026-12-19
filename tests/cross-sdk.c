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
#include <wctype.h>

#define CHECK(expr) do { if(!(expr)) {fprintf(stderr,"FAIL line %d errno %d\n",__LINE__,errno);return 1;} } while(0)

static jmp_buf basic;
static sigjmp_buf saved;
static volatile sig_atomic_t hits;
static void receive(int n){if(n==SIGUSR1) ++hits;}
__attribute__((noinline)) static void jump(int value){longjmp(basic,value);}
__attribute__((noinline)) static void jump_back(void){siglongjmp(saved,19);}

static int wide(void)
{
    CHECK(MB_CUR_MAX==1 && !iswalpha(0x9999));
    CHECK(!setlocale(LC_CTYPE,"unknown") && MB_CUR_MAX==1);
    CHECK(setlocale(LC_ALL,"C.UTF-8") && MB_CUR_MAX==4);
    CHECK(wcwidth(0x9999)==2 && wcwidth(0x6e2f)==2 && wcwidth(0x301)==0);
    CHECK(wcwidth(0)==0 && wcwidth(27)==-1 && wcwidth(0xd800)==-1);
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
    CHECK(sizeof(wchar_t)==4 && !wide());
    pid_t pid=fork();
    CHECK(pid>=0);
    if(!pid) _exit(37);
    int status;
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==37);
    puts("PASS file probes, snprintf, fork and wait status");
    return 0;
}
