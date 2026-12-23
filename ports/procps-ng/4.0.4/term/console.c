/* Windows VT console bindings for the terminfo subset used by procps. */
#include <terminal.h>
#include <term.h>
#include <curses.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <errno.h>
#include <string.h>
#include <strings.h>
#include <limits.h>

int columns=80,lines=24,max_colors=8;
int setupterm(const char *name,int fd,int *error)
{
    struct winsize ws;
    if(!ioctl(fd,TIOCGWINSZ,&ws)){
        columns=ws.ws_col;
        lines=ws.ws_row;
    }
    if(name && !strcmp(name,"dumb")) max_colors=0;
    if(error) *error=1;
    return 0;
}

char *tgoto(const char *cap,int x,int y)
{
    static char buf[48];
    if(strcmp(cap,cursor_address)) return NULL;
    snprintf(buf,sizeof buf,cursor_address,y+1,x+1);
    return buf;
}

char *tparm(const char *cap,int color,...)
{
    static char buf[24];
    if(strcmp(cap,set_a_foreground)) return NULL;
    snprintf(buf,sizeof buf,set_a_foreground,color&7);
    return buf;
}

int putp(const char *text){return fputs(text,stdout);}
int tcdrain(int fd){return isatty(fd)?0:-1;}
int usleep(unsigned us){return poll(NULL,0,(int)(us/1000+!!(us%1000)));}
int pselect(int n,fd_set *r,fd_set *w,fd_set *e,const struct timespec *ts,const sigset_t *mask)
{
    struct pollfd in={0,POLLIN,0};
    if(w || e || n<0 || n>1 || (n && (!r || *r!=1)) ||
       (ts && (ts->tv_sec<0 || ts->tv_sec>INT_MAX/1000-1 || ts->tv_nsec<0 || ts->tv_nsec>=1000000000))){
        errno=EINVAL;
        return -1;
    }
    sigset_t old;
    if(mask && sigprocmask(SIG_SETMASK,mask,&old)) return -1;
    int rc;
    do{
        int delay=ts?(int)(ts->tv_sec*1000+(ts->tv_nsec+999999)/1000000):100;
        rc=poll(&in,(nfds_t)n,delay);
    }while(!rc && !ts);
    if(mask) sigprocmask(SIG_SETMASK,&old,NULL);
    if(r && !rc) *r=0;
    return rc;
}

void *memccpy(void *dest,const void *source,int stop,size_t size)
{
    const char *p=memchr(source,stop,size);
    if(p) size=(size_t)(p-(const char *)source)+1;
    memcpy(dest,source,size);
    return p?(char *)dest+size:NULL;
}

char *strcasestr(const char *s,const char *needle)
{
    size_t len=strlen(needle);
    if(!len) return (char *)s;
    for(;*s;s++) if(!strncasecmp(s,needle,len)) return (char *)s;
    return NULL;
}

char *strtok(char *s,const char *sep)
{
    static char *next;
    if(s) next=s;
    if(!next) return NULL;
    s=next+strspn(next,sep);
    if(!*s) return NULL;
    next=s+strcspn(s,sep);
    if(*next) *next++=0;
    return s;
}

/* Unsupported Native operations must fail without spawning a host shell. */
int setpriority(int which,unsigned who,int value)
{
    (void)which;(void)who;(void)value;
    errno=ENOTSUP;
    return -1;
}
FILE *popen(const char *cmd,const char *mode){(void)cmd;(void)mode;errno=ENOTSUP;return NULL;}
int pclose(FILE *stream){(void)stream;errno=ENOTSUP;return -1;}
int fscanf(FILE *stream,const char *format,...)
{
    (void)stream;(void)format;
    errno=ENOTSUP;
    return EOF;
}
