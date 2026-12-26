#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>

int utimes(const char *path,const struct timeval times[2])
{
    struct timespec stamp[2];
    if(times) for(int i=0;i<2;i++){
        if(times[i].tv_usec<0 || times[i].tv_usec>=1000000){
            errno=EINVAL;
            return -1;
        }
        stamp[i]=(struct timespec){times[i].tv_sec,times[i].tv_usec*1000};
    }
    return utimensat(AT_FDCWD,path,times?stamp:NULL,0);
}
