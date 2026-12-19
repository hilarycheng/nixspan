#include "internal.h"
#include <sys/ioctl.h>
#include <stdarg.h>
#include <termios.h>
API NtReleaseMutant(HANDLE,PLONG);
API NtSetEvent(HANDLE,PLONG);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);

static volatile TtyMessage *message;
static TtyPort port;

const TtyPort *rt_tty_port(void){return &port;}

void rt_tty_inherit(const TtyPort *p,BOOLEAN enable)
{
    /* Do not continue with a partially inheritable channel. */
    if(rt_inherit(p->section,enable) || rt_inherit(p->request,enable) ||
       rt_inherit(p->reply,enable) || rt_inherit(p->guard,enable)) _exit(118);
}

static int finish(int result)
{
    if(NtReleaseMutant(port.guard,NULL)<0) _exit(118);
    return result;
}

static int acquire(void)
{
    NTSTATUS status=NtWaitForSingleObject(port.guard,FALSE,NULL);
    /* An abandoned transaction may still have a pending reply. */
    if(status==0x80) message->failed=1;
    else if(status!=0) return fail(EIO);
    if(message->failed) return finish(fail(EIO));
    return 0;
}

static int transact(ULONG op,ULONG count)
{
    message->op=op;
    message->count=count;
    message->result=-1;
    if(NtSetEvent(port.request,NULL)<0 || NtWaitForSingleObject(port.reply,FALSE,NULL)!=0){
        message->failed=1;
        return fail(EIO);
    }
    LONG n=message->result;
    if(n==TTY_INTERRUPTED && op==TTY_READ) return fail(EINTR);
    if(n<0 || (ULONG)n>count) return fail(EIO);
    return (int)n;
}

static ssize_t tty_read(void *buf,size_t count)
{
    if(acquire()) return -1;
    /* Keep unread bytes on the shared terminal, not in the forked address spaces.
       Check local snapshots before indexing any shared data. */
    ULONG pos=message->pos,len=message->len;
    if(pos>len || len>TTY_CAP) return finish(fail(EIO));
    if(pos==len){
        int n=transact(TTY_READ,TTY_CAP);
        if(n<=0) return finish(n);
        pos=0;
        message->len=len=(ULONG)n;
        for(ULONG i=0;i<len;i++) message->pending[i]=message->bytes[i];
    }
    ULONG take=(ULONG)min(count,len-pos);
    for(ULONG i=0;i<take;i++) ((char *)buf)[i]=message->pending[pos++];
    message->pos=pos;
    return finish((int)take);
}

static ssize_t tty_write(int fd,const void *buf,size_t count)
{
    ULONG n=(ULONG)min(count,TTY_CAP);
    const unsigned char *s=buf;
    /* Never split a UTF-8 sequence at the shared buffer boundary. */
    if(n<count) while(n && (s[n]&0xc0)==0x80) --n;
    if(!n) return fail(EIO);
    if(acquire()) return -1;
    for(ULONG i=0;i<n;i++) message->bytes[i]=(char)s[i];
    return finish(transact(fd==1?TTY_OUT:TTY_ERR,n));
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
       !take_handle(port.reply) || !take_handle(port.guard) || rt_clean_handles()) return -1;
    PVOID view=NULL;
    SIZE_T size=sizeof(TtyMessage);
    if(NtMapViewOfSection(port.section,(HANDLE)(LONG_PTR)-1,&view,0,0,NULL,&size,
        1,0,PAGE_READWRITE)<0 || size<sizeof(TtyMessage)) return -1;
    /* ViewShare for fork. Retain the section handle for a subsequent exec. */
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
    if(acquire()) return -1;
    if(transact(TTY_SIZE,0)) return finish(-1);
    ULONG rows=message->rows,cols=message->cols;
    finish(0);
    if(!rows || !cols || rows>32767 || cols>32767) return fail(EIO);
    *out=(struct winsize){(unsigned short)rows,(unsigned short)cols,0,0};
    return 0;
}

int tcgetattr(int fd,struct termios *out)
{
    if(!isatty(fd)) return -1;
    if(!out) return fail(EFAULT);
    if(acquire()) return -1;
    if(transact(TTY_GET,0)) return finish(-1);
    ULONG raw=message->raw;
    finish(0);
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
    if(acquire()) return -1;
    return finish(transact(raw?TTY_RAW:TTY_LINE,0));
}
