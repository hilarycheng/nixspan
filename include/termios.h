#pragma once
/* Nixspan ABI. Unsupported settings fail with EINVAL. */
typedef unsigned int tcflag_t;
typedef unsigned char cc_t;
#define NCCS 4
#define VMIN 0
#define VTIME 1
#define VQUIT 2
#define VSUSP 3
#define ICRNL 0x100u
#define INLCR 0x40u
#define ICANON 0x2u
#define ECHO 0x8u
#define IEXTEN 0x8000u
#define TCSANOW 0
#define TCSADRAIN 1
#define TCSAFLUSH 2
struct termios {
    tcflag_t c_iflag,c_oflag,c_cflag,c_lflag;
    cc_t c_cc[NCCS];
};
int tcgetattr(int,struct termios *);
int tcsetattr(int,int,const struct termios *);
