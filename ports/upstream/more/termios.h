#pragma once
#include_next <termios.h>
#define TAB3 0x1800
#define TABDLY TAB3

/* Translate cbreak to the corresponding Native console input mode. */
static inline int pager_tcsetattr(int fd,int how,const struct termios *mode)
{
    /* Temporary raw input is serviced by the shell and restored on exit. */
    return nx_tcsetattr(fd,(mode->c_lflag&ICANON)?how:TCSAFLUSH,mode);
}
#undef tcsetattr
#define tcsetattr pager_tcsetattr
