#include <errno.h>
#include <sys/file.h>

int rt_flock(int,int,int);

int flock(int fd,int operation)
{
    int type=operation&~LOCK_NB;
    if(type!=LOCK_EX && type!=LOCK_SH && type!=LOCK_UN){errno=EINVAL;return -1;}
    return rt_flock(fd,type==LOCK_EX?F_WRLCK:type==LOCK_SH?F_RDLCK:F_UNLCK,
                    !!(operation&LOCK_NB));
}
