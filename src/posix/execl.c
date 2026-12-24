#include <unistd.h>
#include <stdarg.h>
#include <errno.h>

static int launch(const char *file,const char *arg,va_list ap,int search)
{
    char *argv[1025];
    unsigned n=0;
    while(arg){
        if(n==1024){errno=E2BIG;return -1;}
        argv[n++]=(char *)arg;
        arg=va_arg(ap,char *);
    }
    argv[n]=NULL;
    return search?execvp(file,argv):execve(file,argv,environ);
}

int execl(const char *file,const char *arg,...)
{
    va_list ap;
    va_start(ap,arg);
    int rc=launch(file,arg,ap,0);
    va_end(ap);
    return rc;
}

int execlp(const char *file,const char *arg,...)
{
    va_list ap;
    va_start(ap,arg);
    int rc=launch(file,arg,ap,1);
    va_end(ap);
    return rc;
}

int execv(const char *path,char *const argv[]){return execve(path,argv,environ);}
