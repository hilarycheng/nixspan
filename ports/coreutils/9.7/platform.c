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
const char *nx_program_name(void);
const char *getprogname(void){return program_name?program_name:nx_program_name();}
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

/* Windows exposes boot time but no utmp login database or Unix load averages. */
#include "readutmp.h"
int read_utmp(const char *file,idx_t *count,STRUCT_UTMP **rows,int options)
{
    if(strcmp(file,UTMP_FILE)){errno=ENOTSUP;return -1;}
    *count=0;
    *rows=NULL;
    if(options&(READ_UTMP_NO_BOOT_TIME|READ_UTMP_USER_PROCESS)) return 0;
    unsigned long long boot,now,bytes;
    if(nx_system_times(&boot,&now,&bytes)) return -1;
    STRUCT_UTMP *row=calloc(1,sizeof *row);
    if(!row) return -1;
    row->ut_type=BOOT_TIME;
    row->ut_ts.tv_sec=(time_t)(boot/10000000)-11644473600LL;
    row->ut_user=row->ut_line=row->ut_id=row->ut_host="";
    *rows=row;
    *count=1;
    return 0;
}

int getloadavg(double *values,int size)
{
    (void)values;(void)size;
    errno=ENOTSUP;
    return -1;
}

int lchmod(const char *path,mode_t mode)
{
    return fchmodat(AT_FDCWD,path,mode,AT_SYMLINK_NOFOLLOW);
}

int faccessat(int fd,const char *path,int mode,int flags)
{
    if(fd!=AT_FDCWD || (flags&~AT_EACCESS)){errno=ENOTSUP;return -1;}
    return access(path,mode);
}
