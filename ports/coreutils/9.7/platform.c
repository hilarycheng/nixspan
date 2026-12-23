#include <config.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <locale.h>
#include "progname.h"
#include "localcharset.h"
#include "openat.h"

/* Native libc writes synchronously and has just one UTF-8 locale. */
size_t __fpending(FILE *stream){(void)stream;return 0;}
const char *getprogname(void){return program_name;}
const char *locale_charset(void){return "UTF-8";}
int getpagesize(void){return 4096;}
int setlocale_null_r(int category,char *buf,size_t size)
{
    const char *locale=setlocale(category,NULL);
    if(!locale) return EINVAL;
    size_t n=strlen(locale);
    if(n>=size) return ERANGE;
    memcpy(buf,locale,n+1);
    return 0;
}

bool openat_needs_fchdir(void){return true;}
int dirfd(DIR *d){(void)d;errno=ENOTSUP;return -1;}
int fchdir(int fd){(void)fd;errno=ENOTSUP;return -1;}
int fchmodat(int fd,const char *path,mode_t mode,int flags)
{
    if(fd!=AT_FDCWD || (flags&~AT_SYMLINK_NOFOLLOW)){errno=ENOTSUP;return -1;}
    return chmod(path,mode);
}
int fchownat(int fd,const char *path,uid_t uid,gid_t gid,int flags)
{
    if(fd!=AT_FDCWD || (flags&~AT_SYMLINK_NOFOLLOW)){errno=ENOTSUP;return -1;}
    return flags?lchown(path,uid,gid):chown(path,uid,gid);
}

/* Select the upstream read/write path when the kernel copy is unavailable. */
ssize_t copy_file_range(int src,off_t *from,int dest,off_t *to,size_t n,int flags)
{
    (void)src;(void)from;(void)dest;(void)to;(void)n;(void)flags;
    errno=ENOSYS;
    return -1;
}

int setvbuf(FILE *stream,char *buf,int mode,size_t size)
{
    (void)stream;(void)buf;(void)size;
    if(mode==_IONBF || mode==_IOLBF) return 0;
    errno=ENOTSUP;
    return -1;
}

int getgroups(int size,gid_t *groups)
{
    if(size<0){errno=EINVAL;return -1;}
    if(size){
        if(!groups){errno=EFAULT;return -1;}
        groups[0]=getgid();
    }
    return 1;
}
