#include <config.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <locale.h>

__declspec(dllimport) long __stdcall NtDelayExecution(unsigned char,const long long *);
int nanosleep(const struct timespec *value,struct timespec *remaining)
{
    (void)remaining;
    if(!value || value->tv_sec<0 || value->tv_nsec<0 || value->tv_nsec>=1000000000){
        errno=EINVAL;
        return -1;
    }
    if(value->tv_sec>=922337203685){errno=EOVERFLOW;return -1;}
    long long interval=-(value->tv_sec*10000000+(value->tv_nsec+99)/100);
    if(interval && NtDelayExecution(0,&interval)<0){errno=EIO;return -1;}
    return 0;
}

int nx_utility_kill(pid_t pid,int signal_number)
{
    if(nx_process_signal(pid,NULL,signal_number)) return 0;
    errno=ESRCH;
    return -1;
}

char *nl_langinfo(int item)
{
    return item==1?(nx_mb_cur_max()>1?"UTF-8":"ANSI_X3.4-1968"):"";
}

struct lconv *localeconv(void)
{
    static struct lconv locale={".","",""};
    return &locale;
}

char *nx_ctime(const time_t *seconds)
{
    static char result[32];
    struct tm value;
    return localtime_r(seconds,&value) &&
        strftime(result,sizeof result,"%a %b %e %H:%M:%S %Y\n",&value)?result:NULL;
}

double atof(const char *s){return strtod(s,NULL);}

char *strtok_r(char *s,const char *delimiters,char **context)
{
    if(!s) s=*context;
    s+=strspn(s,delimiters);
    if(!*s){*context=s;return NULL;}
    *context=s+strcspn(s,delimiters);
    if(**context) *(*context)++=0;
    return s;
}

char *strtok(char *s,const char *delimiters)
{
    static char *next;
    if(!s && !next) return NULL;
    return strtok_r(s,delimiters,&next);
}

wint_t fgetwc(FILE *stream)
{
    mbstate_t state={0};
    for(;;){
        int c=fgetc(stream);
        if(c==EOF){
            if(!mbsinit(&state)) errno=EILSEQ;
            return WEOF;
        }
        char byte=(char)c;
        wchar_t wc;
        size_t n=mbrtowc(&wc,&byte,1,&state);
        if(n==(size_t)-1) return WEOF;
        if(n!=(size_t)-2) return (wint_t)wc;
    }
}

wint_t fputwc(wchar_t wc,FILE *stream)
{
    mbstate_t state={0};
    char buf[4];
    size_t size=wcrtomb(buf,wc,&state);
    return size==(size_t)-1 || fwrite(buf,1,size,stream)!=size?WEOF:(wint_t)wc;
}


size_t strxfrm(char *dst,const char *src,size_t n)
{
    size_t len=strlen(src);
    if(n>len) memcpy(dst,src,len+1);
    return len;
}

void explicit_bzero(void *s,size_t n)
{
    volatile unsigned char *p=s;
    while(n--) *p++=0;
}

static int exec_args(const char *file,const char *arg,va_list rest,int search)
{
    char *argv[1025];
    size_t n=0;
    while(arg){
        if(n==1024){errno=E2BIG;return -1;}
        argv[n++]=(char *)arg;
        arg=va_arg(rest,const char *);
    }
    argv[n]=NULL;
    return search?execvp(file,argv):execve(file,argv,environ);
}
int execl(const char *file,const char *arg,...)
{
    va_list rest;
    va_start(rest,arg);
    int rc=exec_args(file,arg,rest,0);
    va_end(rest);
    return rc;
}
int execlp(const char *file,const char *arg,...)
{
    va_list rest;
    va_start(rest,arg);
    int rc=exec_args(file,arg,rest,1);
    va_end(rest);
    return rc;
}

#include <fcntl.h>
#include <sys/stat.h>
int lchmodat(int fd,const char *name,mode_t mode){
    return fchmodat(fd,name,mode,AT_SYMLINK_NOFOLLOW);
}
int mkfifoat(int fd,const char *name,mode_t mode){errno=ENOTSUP;return -1;}
int mknodat(int fd,const char *name,mode_t mode,dev_t dev){errno=ENOTSUP;return -1;}
