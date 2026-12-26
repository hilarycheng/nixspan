/* The Native console supports one terminal per process. Deliver an input
   interrupt only after read has released the shared terminal guard. */
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#undef tcgetattr
#undef tcsetattr
#undef read

int rt_set_console(int,int,const struct nx_console_mode *,int);
int rt_tty_flush(int);
static int input_signals,raw_echo;
static tcflag_t raw_translations;

/* The terminal broker completes writes synchronously. There is no
   output queue to drain or discard after a successful write. */
int tcdrain(int fd)
{
    return isatty(fd)?0:-1;
}

int tcflush(int fd,int what)
{
    if(what==TCIFLUSH || what==TCIOFLUSH) return rt_tty_flush(fd);
    if(what==TCOFLUSH) return tcdrain(fd);
    errno=EINVAL;
    return -1;
}

int tcsendbreak(int fd,int duration)
{
    (void)duration;
    if(!isatty(fd)) return -1;
    errno=ENOTSUP;
    return -1;
}
static const cc_t defaults[NCCS]={1,0,0,0,4,0,127,21,3,17,19};

/* A Windows console has no programmable serial line rate. */
speed_t cfgetospeed(const struct termios *t){(void)t;return B38400;}
speed_t cfgetispeed(const struct termios *t){return cfgetospeed(t);}
int cfsetospeed(struct termios *t,speed_t speed)
{
    if(speed==cfgetospeed(t)) return 0;
    errno=EINVAL;
    return -1;
}
int cfsetispeed(struct termios *t,speed_t speed)
{
    return speed?cfsetospeed(t,speed):0;
}

int nx_tcgetattr(int fd,struct termios *mode)
{
    if(!mode){errno=EFAULT;return -1;}
    struct nx_console_mode console;
    if(tcgetattr(fd,&console)) return -1;
    mode->c_iflag=console.c_iflag;
    mode->c_oflag=console.c_oflag;
    mode->c_cflag=CS8;
    mode->c_lflag=console.c_lflag|(input_signals?ISIG:0);
    if(!(mode->c_lflag&ICANON)){
        if(raw_echo) mode->c_lflag|=ECHO;
        mode->c_iflag|=raw_translations;
    }
    memcpy(mode->c_cc,defaults,sizeof defaults);
    memcpy(mode->c_cc,console.c_cc,sizeof console.c_cc);
    return 0;
}

int nx_tcsetattr(int fd,int action,const struct termios *mode)
{
    if(!mode){errno=EFAULT;return -1;}
    struct nx_console_mode console;
    size_t n=sizeof console.c_cc;
    if(mode->c_cflag!=CS8 || memcmp(mode->c_cc+n,defaults+n,sizeof defaults-n) ||
       ((mode->c_lflag&ISIG) && (mode->c_lflag&ICANON))){
        errno=EINVAL;
        return -1;
    }
    /* Console input has no serial parity errors to report. */
    console.c_iflag=mode->c_iflag&~IGNPAR;
    console.c_oflag=mode->c_oflag;
    console.c_lflag=mode->c_lflag&~ISIG;
    console.c_cflag=0;
    memcpy(console.c_cc,mode->c_cc,n);
    /* Windows requires line mode for console echo. POSIX cbreak can
       keep echo and CR mapping independently. Apply those at read time. */
    int noncanonical=!(console.c_lflag&ICANON);
    if(noncanonical){
        console.c_lflag&=~ECHO;
        console.c_iflag&=~(ICRNL|INLCR);
    }
    if(action==TCSAFLUSH){
        if(tcflush(fd,TCIFLUSH)) return -1;
        if(!(mode->c_lflag&ICANON)) console.c_iflag&=~(BRKINT|ICRNL);
        if(rt_set_console(fd,TCSADRAIN,&console,1)) return -1;
    }else if(action==TCSADRAIN && !(console.c_lflag&ICANON)){
        /* A foreground application needs brokered reads in raw mode. */
        if(rt_set_console(fd,action,&console,1)) return -1;
    }else if(tcsetattr(fd,action,&console)) return -1;
    input_signals=!!(mode->c_lflag&ISIG);
    raw_echo=noncanonical && (mode->c_lflag&ECHO);
    raw_translations=noncanonical?mode->c_iflag&(ICRNL|INLCR):0;
    return 0;
}

int tcflow(int fd,int op)
{
    if(!isatty(fd)) return -1;
    errno=op==TCOOFF || op==TCOON || op==TCIOFF || op==TCION?ENOTSUP:EINVAL;
    return -1;
}

ssize_t nx_read(int fd,void *dst,size_t n)
{
    if((input_signals || raw_echo || raw_translations) && n && isatty(fd)){
        ssize_t got=read(fd,dst,input_signals?1:n);
        if(input_signals && got==1 && *(unsigned char *)dst==defaults[VINTR]){
            raise(SIGINT);
            errno=EINTR;
            return -1;
        }
        if(got>0 && raw_translations){
            char *p=dst;
            for(ssize_t i=0;i<got;i++){
                if(p[i]=='\r' && (raw_translations&ICRNL)) p[i]='\n';
                else if(p[i]=='\n' && (raw_translations&INLCR)) p[i]='\r';
            }
        }
        if(got>0 && raw_echo){
            int saved=errno;
            if(isatty(STDOUT_FILENO)) (void)write(STDOUT_FILENO,dst,(size_t)got);
            else if(isatty(STDERR_FILENO)) (void)write(STDERR_FILENO,dst,(size_t)got);
            errno=saved;
        }
        return got;
    }
    return read(fd,dst,n);
}
