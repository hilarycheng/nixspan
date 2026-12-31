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
static int input_signals,raw_echo,configured;
/* The broker transports line mode and line echo. The SDK handles the
   remaining input translations and keeps serial attributes for this tty.
   Windows handles processed Ctrl+C and editing in canonical mode. */
#define LINE_EDIT (IEXTEN|ECHOE|ECHOK)
#define SERIAL_INPUT (BRKINT|IGNPAR|IXON|ISTRIP)
static tcflag_t raw_translations,raw_noflush;
static tcflag_t serial_input,output_flags,editing=LINE_EDIT;
static cc_t raw_quit=CQUIT,raw_susp=CSUSP,raw_eof=4,raw_intr=3;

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
static const cc_t defaults[NCCS]={1,0,CQUIT,CSUSP,4,_POSIX_VDISABLE,127,21,3,17,19};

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
    mode->c_iflag=console.c_iflag|serial_input;
    mode->c_oflag=output_flags;
    mode->c_cflag=CS8|CREAD;
    mode->c_lflag=console.c_lflag|editing;
    memcpy(mode->c_cc,defaults,sizeof defaults);
    mode->c_cc[VMIN]=console.c_cc[VMIN];
    mode->c_cc[VTIME]=console.c_cc[VTIME];
    if(!(mode->c_lflag&ICANON)){
        if(input_signals) mode->c_lflag|=ISIG;
        if(raw_echo) mode->c_lflag|=ECHO;
        mode->c_iflag|=raw_translations;
        mode->c_lflag|=raw_noflush;
        mode->c_cc[VQUIT]=raw_quit;
        mode->c_cc[VSUSP]=raw_susp;
        mode->c_cc[VEOF]=raw_eof;
        mode->c_cc[VINTR]=raw_intr;
    }else{
        mode->c_lflag|=ISIG;
        if(!configured){
            mode->c_iflag|=BRKINT;
            mode->c_oflag|=OPOST;
        }
    }
    return 0;
}

int nx_tcsetattr(int fd,int action,const struct termios *mode)
{
    if(!mode){errno=EFAULT;return -1;}
    struct nx_console_mode console;
    size_t n=sizeof console.c_cc;
    int noncanonical=!(mode->c_lflag&ICANON);
    /* The console receiver is always enabled. Raw clients such as tmux
       also pass plain CS8 when replacing all control flags. */
    if((mode->c_cflag&~CREAD)!=CS8 || (!noncanonical && !(mode->c_lflag&ISIG)) ||
       (mode->c_oflag&~(OPOST|ONLCR)) || (mode->c_cc[VQUIT]!=CQUIT && mode->c_cc[VQUIT]) ||
       (mode->c_cc[VSUSP]!=CSUSP && mode->c_cc[VSUSP])){
        errno=EINVAL;
        return -1;
    }
    for(size_t i=n;i<sizeof defaults;i++){
        if(noncanonical && (i==VEOF || i==VINTR)) continue;
        if(i==VEOL && !mode->c_cc[i]) continue;
        if(mode->c_cc[i]!=defaults[i]){errno=EINVAL;return -1;}
    }
    /* Console input has no serial parity errors to report. */
    console.c_iflag=mode->c_iflag&~SERIAL_INPUT;
    console.c_oflag=0;
    console.c_lflag=mode->c_lflag&~(ISIG|LINE_EDIT);
    console.c_cflag=0;
    memcpy(console.c_cc,mode->c_cc,n);
    console.c_cc[VQUIT]=console.c_cc[VSUSP]=0;
    /* Windows requires line mode for console echo. POSIX cbreak can
       keep echo and CR mapping independently. Apply those at read time. */
    if(noncanonical){
        /* VEOF has no effect outside line mode. The broker never flushes
           queued input on a cooperative signal. Keep the POSIX settings
           here without extending the console protocol. */
        console.c_lflag&=~(ECHO|NOFLSH);
        console.c_iflag&=~(ICRNL|INLCR);
    }
    if(action==TCSAFLUSH){
        if(tcflush(fd,TCIFLUSH)) return -1;
        if(rt_set_console(fd,TCSADRAIN,&console,1)) return -1;
    }else if(noncanonical){
        /* TCSANOW changes the mode immediately. It needs the same
           foreground read and poll path as TCSADRAIN. */
        if(rt_set_console(fd,action,&console,1)) return -1;
    }else if(tcsetattr(fd,action,&console)) return -1;
    configured=1;
    serial_input=mode->c_iflag&SERIAL_INPUT;
    output_flags=mode->c_oflag;
    editing=mode->c_lflag&LINE_EDIT;
    input_signals=noncanonical && (mode->c_lflag&ISIG);
    raw_noflush=mode->c_lflag&NOFLSH;
    raw_eof=mode->c_cc[VEOF];
    raw_intr=mode->c_cc[VINTR];
    raw_quit=mode->c_cc[VQUIT];
    raw_susp=mode->c_cc[VSUSP];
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
    if((input_signals || raw_echo || raw_translations || (serial_input&ISTRIP)) && n && isatty(fd)){
        ssize_t got=read(fd,dst,input_signals?1:n);
        if(got>0 && (serial_input&ISTRIP))
            for(ssize_t i=0;i<got;i++) ((unsigned char *)dst)[i]&=0x7f;
        if(input_signals && got==1 && raw_intr!=_POSIX_VDISABLE && *(unsigned char *)dst==raw_intr){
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
