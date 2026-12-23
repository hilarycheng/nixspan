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
    /* The shell owns console input. Only switch mode if the terminal is raw. */
    struct termios mode;
    if(isatty(STDIN_FILENO) && !tcgetattr(STDIN_FILENO,&mode) && !(mode.c_lflag&ICANON)){
        const struct termios line={ICRNL,0,0,ICANON|ECHO,{1,0,0,0}};
        if(tcsetattr(STDIN_FILENO,TCSANOW,&line)){
            fputs("reset: cannot restore terminal input\n",stderr);
            return 1;
        }
    }
    static const char reset[]="\033c";
    return write(STDOUT_FILENO,reset,sizeof reset-1)!=sizeof reset-1;
}
