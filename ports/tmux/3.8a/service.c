/* tmux already forked the server in proc_fork_and_daemon. Only that
   direct child can retain the job after the original client exits. */
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int rt_service_detach(void);
int daemon(int nochdir,int noclose)
{
    if(!nochdir || noclose){errno=ENOTSUP;return -1;}
    if(rt_service_detach()) return -1;
    int fd=open("/dev/null",O_RDWR);
    if(fd<0) return -1;
    for(int i=0;i<3;i++){
        if(dup2(fd,i)<0){
            int saved=errno;
            close(fd);
            errno=saved;
            return -1;
        }
    }
    return fd>2?close(fd):0;
}
