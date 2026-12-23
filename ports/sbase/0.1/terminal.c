#include <unistd.h>
#include <termios.h>
#include <sys/ioctl.h>
#include "libc/stdio.h"
#include <string.h>

int main(int argc,char **argv)
{
    if(!strcmp(NX_NAME,"clear")){
        if(argc!=1) return 2;
        return fputs("\033[H\033[2J",stdout)<0;
    }
    if(!strcmp(NX_NAME,"tty")){
        int silent=argc==2 && !strcmp(argv[1],"-s");
        if(argc!=1 && !silent) return 2;
        int ok=isatty(0);
        if(!silent) puts(ok?"/dev/tty":"not a tty");
        return !ok;
    }
    struct termios t;
    if(!isatty(0) || tcgetattr(0,&t)){
        fputs("stty: cannot read terminal settings\n",stderr);
        return 1;
    }
    if(argc==1 || (argc==2 && !strcmp(argv[1],"-a"))){
        puts(t.c_lflag&ICANON?"icanon echo icrnl":"-icanon -echo -icrnl");
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"size")){
        struct winsize w;
        if(ioctl(0,TIOCGWINSZ,&w)) return 1;
        printf("%u %u\n",(unsigned)w.ws_row,(unsigned)w.ws_col);
        return 0;
    }
    if(argc!=2 || (strcmp(argv[1],"sane") && strcmp(argv[1],"raw") && strcmp(argv[1],"-raw"))){
        fputs("usage: stty [-a | size | sane | raw | -raw]\n",stderr);
        return 2;
    }
    int raw=!strcmp(argv[1],"raw");
    if(raw==!(t.c_lflag&ICANON)) return 0;
    t.c_lflag=raw?0:ICANON|ECHO;
    t.c_iflag=raw?0:ICRNL;
    if(!tcsetattr(0,TCSANOW,&t)) return 0;
    fputs("stty: mode change denied by terminal host\n",stderr);
    return 1;
}
