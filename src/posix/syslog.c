#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <syslog.h>
#include <unistd.h>

/* There is no syslog daemon. Use the inherited diagnostic stream. */
static const char *tag;
static int with_pid;
void openlog(const char *name,int flags,int facility)
{
    (void)facility;
    tag=name;
    with_pid=flags&LOG_PID;
}
void closelog(void){tag=NULL;with_pid=0;}
void syslog(int priority,const char *format,...)
{
    va_list args;
    va_start(args,format);
    vsyslog(priority,format,args);
    va_end(args);
}
void vsyslog(int priority,const char *format,va_list args)
{
    (void)priority;
    int saved=errno;
    if(tag) fprintf(stderr,"%s",tag);
    if(with_pid) fprintf(stderr,"[%d]",(int)getpid());
    if(tag || with_pid) fputs(": ",stderr);
    vfprintf(stderr,format,args);
    fputc('\n',stderr);
    errno=saved;
}
