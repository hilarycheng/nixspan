#include <errno.h>
#include <limits.h>
#include <pwd.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

static int user_done;
void setpwent(void){user_done=0;}
void endpwent(void){user_done=0;}
char *getlogin(void)
{
    int saved=errno;
    if(!isatty(0) && !isatty(1) && !isatty(2)){errno=ENXIO;return NULL;}
    errno=saved;
    struct passwd *user=getpwuid(getuid());
    return user?user->pw_name:NULL;
}

int rt_tmpfd(void);
FILE *tmpfile(void)
{
    int fd=rt_tmpfd();
    if(fd<0) return NULL;
    FILE *stream=fdopen(fd,"w+b");
    if(!stream){
        int saved=errno;
        close(fd);
        errno=saved;
    }
    return stream;
}

struct passwd *getpwent(void)
{
    if(user_done) return NULL;
    user_done=1;
    return getpwuid(getuid());
}

/* Synthetic IDs never confer token privileges. Fail closed on any change. */
int seteuid(uid_t id){if(id==geteuid()) return 0;errno=EPERM;return -1;}
int setegid(gid_t id){if(id==getegid()) return 0;errno=EPERM;return -1;}
int initgroups(const char *name,gid_t gid){(void)name;(void)gid;errno=EPERM;return -1;}
int setrlimit(int resource,const struct rlimit *requested)
{
    struct rlimit now;
    if(!requested){errno=EFAULT;return -1;}
    if(getrlimit(resource,&now)) return -1;
    if(now.rlim_cur==requested->rlim_cur && now.rlim_max==requested->rlim_max) return 0;
    errno=ENOTSUP;
    return -1;
}

int rt_mkdtemp(char *);
char *rt_realpath(const char *,char *,size_t);
char *mkdtemp(char *pattern){return rt_mkdtemp(pattern)?NULL:pattern;}
char *realpath(const char *name,char *buffer)
{
    if(!name){errno=EINVAL;return NULL;}
    char *out=buffer?buffer:malloc(PATH_MAX);
    if(!out) return NULL;
    if(rt_realpath(name,out,PATH_MAX)) return out;
    if(!buffer) free(out);
    return NULL;
}

int getpagesize(void){return (int)sysconf(_SC_PAGESIZE);}

char *ctime_r(const time_t *clock,char *buf)
{
    struct tm tm;
    if(!clock || !buf){errno=EINVAL;return NULL;}
    if(!localtime_r(clock,&tm)) return NULL;
    if(strftime(buf,26,"%a %b %e %H:%M:%S %Y\n",&tm)!=25){errno=EOVERFLOW;return NULL;}
    return buf;
}

char *ctime(const time_t *clock)
{
    static char buf[26];
    return ctime_r(clock,buf);
}
