#define _GNU_SOURCE
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#define TRACE(name) do { \
    int saved=errno; \
    static int seen; \
    if(!seen){ \
        static const char line[]="NXCALL " #name "\n"; \
        seen=1; \
        ssize_t n=write(STDERR_FILENO,line,sizeof line-1); \
        if(n!=(ssize_t)sizeof line-1) _exit(125); \
    } \
    errno=saved; \
} while(0)
#define WRAP(type,name,args,call) \
    extern __typeof__(name) __real_##name; \
    type __wrap_##name args {TRACE(name);return __real_##name call;}

WRAP(int,abs,(int n),(n))
WRAP(int,atexit,(void (*fn)(void)),(fn))
WRAP(int,chmod,(const char *p,mode_t mode),(p,mode))
WRAP(void,flockfile,(FILE *f),(f))
WRAP(void,freeaddrinfo,(struct addrinfo *a),(a))
WRAP(int,fsync,(int fd),(fd))
WRAP(int,ftruncate64,(int fd,off64_t n),(fd,n))
WRAP(void,funlockfile,(FILE *f),(f))
WRAP(int,getaddrinfo,(const char *p,const char *s,const struct addrinfo *h,struct addrinfo **a),(p,s,h,a))
WRAP(ssize_t,getrandom,(void *p,size_t n,unsigned flags),(p,n,flags))
WRAP(int,getrlimit64,(__rlimit_resource_t r,struct rlimit64 *l),(r,l))
WRAP(struct tm *,gmtime_r,(const time_t *t,struct tm *out),(t,out))
WRAP(int,link,(const char *a,const char *b),(a,b))
WRAP(struct tm *,localtime_r,(const time_t *t,struct tm *out),(t,out))
WRAP(int,mkstemp64,(char *p),(p))
WRAP(char *,strchrnul,(const char *s,int c),(s,c))
WRAP(int,utime,(const char *p,const struct utimbuf *t),(p,t))
