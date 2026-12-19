#pragma once
/* Keep the four control characters of the existing console transport ABI.
   The cross SDK adds line editing defaults and cooperative input signals. */
#define termios nx_console_mode
#include_next <termios.h>
#undef termios
#undef NCCS
#define NCCS 12
#define VEOF 4
#define VEOL 5
#define VERASE 6
#define VKILL 7
#define VINTR 8
#define ISIG 1u
#define ECHOK 0x20u
#define ECHONL 0x40u
#define INPCK 0x10u
#define ISTRIP 0x20u
#define IXON 0x400u
#define CSIZE 0x30u
#define CS8 0x30u
#define PARENB 0x100u
#define TCOOFF 0
#define TCOON 1
struct termios {
    tcflag_t c_iflag,c_oflag,c_cflag,c_lflag;
    cc_t c_cc[NCCS];
};
#define tcgetattr nx_tcgetattr
#define tcsetattr nx_tcsetattr
int nx_tcgetattr(int,struct termios *);
int nx_tcsetattr(int,int,const struct termios *);
int tcflow(int,int);
