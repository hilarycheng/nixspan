/* Private test prefix only. Launch the probe via the normal worker lease. */
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
int main(int argc,char **argv)
{
    if(argc<3) return 125;
    if(mkfifo("session.fifo",0600)) return 121;
    int fd=open("session.fifo",O_RDWR|O_NONBLOCK|O_CLOEXEC);
    if(fd<0 || dup2(fd,15)!=15 || write(fd,"exec",4)!=4) return 122;
    char *args[]={"netprobe","session",argv[argc-1],NULL};
    execvp("/bin/netprobe",args);
    return 126;
}
