#include "internal.h"
#include <sys/ioctl.h>
#include <stdarg.h>
#include <termios.h>
API NtSetEvent(HANDLE,PLONG);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);

static volatile TtyMessage *message;
static TtyPort port;

static int transact(ULONG op,ULONG count)
{
    message->op=op;
    message->count=count;
    message->result=-1;
    if(NtSetEvent(port.request,NULL)<0 || NtWaitForSingleObject(port.reply,FALSE,NULL)!=0)
        return fail(EIO);
    LONG n=message->result;
    if(n==TTY_INTERRUPTED && op==TTY_READ) return fail(EINTR);
    if(n<0 || (ULONG)n>count) return fail(EIO);
    return (int)n;
}

static ssize_t tty_read(void *buf,size_t count)
{
    static char line[TTY_CAP];
    static size_t pos,len;
    if(pos==len){
        int n=transact(TTY_READ,TTY_CAP);
        if(n<=0) return n;
        pos=0;
        len=(size_t)n;
        for(size_t i=0;i<len;i++) line[i]=message->bytes[i];
    }
    size_t take=min(count,len-pos);
    for(size_t i=0;i<take;i++) ((char *)buf)[i]=line[pos++];
    return (ssize_t)take;
}

static ssize_t tty_write(int fd,const void *buf,size_t count)
{
    ULONG n=(ULONG)min(count,TTY_CAP);
    const unsigned char *s=buf;
    /* Never split a UTF-8 sequence at the shared buffer boundary. */
    if(n<count) while(n && (s[n]&0xc0)==0x80) --n;
    if(!n) return fail(EIO);
    for(ULONG i=0;i<n;i++) message->bytes[i]=(char)s[i];
    return transact(fd==1?TTY_OUT:TTY_ERR,n);
}

static int take_handle(HANDLE h)
{
    struct { BOOLEAN inherit,protect; } attr;
    return (LONG_PTR)h>0 && !((ULONG_PTR)h&3) &&
           NtQueryObject(h,(OBJECT_INFORMATION_CLASS)4,&attr,sizeof attr,NULL)>=0 &&
           attr.inherit && !attr.protect && !rt_inherit(h,FALSE);
}

int rt_import_tty(const TtyPort *p)
{
    port=*p;
    if(port.magic!=TTY_MAGIC || port.parent!=(ULONG)getppid() ||
       !take_handle(port.section) || !take_handle(port.request) ||
       !take_handle(port.reply) || rt_clean_handles()) return -1;
    PVOID view=NULL;
    SIZE_T size=sizeof(TtyMessage);
    if(NtMapViewOfSection(port.section,(HANDLE)(LONG_PTR)-1,&view,0,0,NULL,&size,
        2,0,PAGE_READWRITE)<0 || size<sizeof(TtyMessage)) return -1;
    NtClose(port.section);
    message=view;
    rt_set_io(tty_read,tty_write);
    return 0;
}

int ioctl(int fd,unsigned long request,...)
{
    if(!isatty(fd)) return -1;
    if(request!=TIOCGWINSZ) return fail(ENOTTY);
    va_list args;
    va_start(args,request);
    struct winsize *out=va_arg(args,struct winsize *);
    va_end(args);
    if(!out) return fail(EFAULT);
    if(transact(TTY_SIZE,0)) return -1;
    ULONG rows=message->rows,cols=message->cols;
    if(!rows || !cols || rows>32767 || cols>32767) return fail(EIO);
    *out=(struct winsize){(unsigned short)rows,(unsigned short)cols,0,0};
    return 0;
}

int tcgetattr(int fd,struct termios *out)
{
    if(!isatty(fd)) return -1;
    if(!out) return fail(EFAULT);
    if(transact(TTY_GET,0)) return -1;
    ULONG raw=message->raw;
    if(raw>1) return fail(EIO);
    *out=(struct termios){raw?0:ICRNL,0,0,raw?0:ICANON|ECHO,{1,0,0,0}};
    return 0;
}

int tcsetattr(int fd,int action,const struct termios *in)
{
    if(!isatty(fd)) return -1;
    if(!in) return fail(EFAULT);
    /* Console output is synchronous. There is no output queue to drain. */
    if((action!=TCSANOW && action!=TCSADRAIN) || in->c_oflag || in->c_cflag ||
       in->c_cc[VMIN]!=1 || in->c_cc[VTIME] || in->c_cc[VSUSP] || in->c_cc[VQUIT])
        return fail(EINVAL);
    int raw=!in->c_lflag && !in->c_iflag;
    if(!raw && (in->c_lflag!=(ICANON|ECHO) || in->c_iflag!=ICRNL)) return fail(EINVAL);
    return transact(raw?TTY_RAW:TTY_LINE,0);
}
