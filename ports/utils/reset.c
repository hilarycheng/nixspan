#include <termios.h>
#include <unistd.h>
#include "libc/stdio.h"

int main(int argc,char **argv)
{
    (void)argv;
    if(argc!=1){
        fputs("usage: reset\n",stderr);
        return 2;
    }
    if(!isatty(STDOUT_FILENO)){
        fputs("reset: stdout is not a terminal\n",stderr);
        return 1;
    }
    if(isatty(STDIN_FILENO)){
        struct termios mode;
        const struct termios line={ICRNL,0,0,ICANON|ECHO,{1,0,0,0}};
        if(tcgetattr(STDIN_FILENO,&mode) ||
           (mode.c_lflag!=line.c_lflag && tcsetattr(STDIN_FILENO,TCSANOW,&line))){
            fputs("reset: cannot restore terminal input\n",stderr);
            return 1;
        }
    }
    static const char reset[]="\033c";
    return write(STDOUT_FILENO,reset,sizeof reset-1)!=sizeof reset-1;
}
