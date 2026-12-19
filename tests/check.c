#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>
#ifdef NATIVE
#include <sys/ioctl.h>
#endif

#define TEST(x) do {if(!(x)) return __LINE__;} while(0)
int api_test(void)
{
    static int a[2],b[2],status;
    static char c;
    volatile int local=42;
    pid_t owner=getpid();
    TEST(getppid()>0 && owner>0);
    TEST(waitpid(-1,&status,0)==-1 && errno==ECHILD);
    TEST(close(-1)==-1 && errno==EBADF);
    TEST(pipe(a)==0 && pipe(b)==0);
#ifdef NATIVE
    struct winsize size={1,2,3,4};
    TEST(!isatty(-1) && errno==EBADF);
    TEST(ioctl(-1,TIOCGWINSZ,&size)==-1 && errno==EBADF);
    TEST(!isatty(a[0]) && errno==ENOTTY);
    TEST(ioctl(a[1],TIOCGWINSZ,&size)==-1 && errno==ENOTTY);
    TEST(size.ws_row==1 && size.ws_col==2 && size.ws_xpixel==3 && size.ws_ypixel==4);
#endif
    pid_t child=fork();
    TEST(child>=0);
    if(!child){
        if(getppid()!=owner || getpid()==owner || local!=42) _exit(90);
        local=17;
        if(close(a[1]) || close(b[0])) _exit(91);
        if(read(a[0],&c,1)!=1 || c!='X' || read(a[0],&c,1)!=0) _exit(92);
        if(write(b[1],"Y",1)!=1 || close(b[1]) || close(a[0])) _exit(93);
        _exit(local);
    }
    TEST(close(a[0])==0 && close(b[1])==0);
    TEST(waitpid(child,&status,WNOHANG)==0);
    TEST(write(a[1],"X",1)==1 && close(a[1])==0);
    TEST(read(b[0],&c,1)==1 && c=='Y' && read(b[0],&c,1)==0);
    TEST(close(b[0])==0 && close(b[0])==-1 && errno==EBADF);
    TEST(waitpid(-1,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==17);
    TEST(local==42 && waitpid(child,&status,0)==-1 && errno==ECHILD);
    TEST(pipe(a)==0 && close(a[0])==0);
    TEST(write(a[1],"X",1)==-1 && errno==EPIPE);
    TEST(close(a[1])==0);
    return 0;
}
