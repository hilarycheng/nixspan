#include "libc/stdio.h"

int main(int argc,char **argv)
{
    (void)argv;
    if(argc!=1){
        fputs("usage: clear\n",stderr);
        return 2;
    }
    return fputs("\033[H\033[2J",stdout)<0;
}
