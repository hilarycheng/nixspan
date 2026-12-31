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
#define VSTART 9
#define VSTOP 10
/* The console has no quit or suspend key. Use the POSIX disabled value. */
#define CQUIT 0xff
#define CSUSP 0xff
#define IGNBRK 1u
#define BRKINT 2u
#define IGNPAR 4u
#define PARMRK 8u
#define IGNCR 0x80u
#define IXOFF 0x1000u
#define OPOST 1u
#define ONLCR 4u
#define CS5 0u
#define CS6 0x10u
#define CS7 0x20u
#define CSTOPB 0x40u
#define CREAD 0x80u
#define PARODD 0x200u
#define HUPCL 0x400u
#define CLOCAL 0x800u
#define ECHOE 0x10u
#define NOFLSH 0x80u
#define TOSTOP 0x100u
#define ISIG 1u
#define ECHOK 0x20u
#define ECHONL 0x40u
#define INPCK 0x10u
#define ISTRIP 0x20u
#define IXON 0x400u
#ifndef IXANY
#define IXANY 0x800u
#endif
#define CSIZE 0x30u
#define CS8 0x30u
#define PARENB 0x100u
#define TCIFLUSH 0
#define TCOFLUSH 1
#define TCIOFLUSH 2
int tcflush(int,int);
int tcdrain(int);
int tcsendbreak(int,int);
#define TCOOFF 0
#define TCOON 1
#define TCIOFF 2
#define TCION 3
struct termios {
    tcflag_t c_iflag,c_oflag,c_cflag,c_lflag;
    cc_t c_cc[NCCS];
};
#define tcgetattr nx_tcgetattr
#define tcsetattr nx_tcsetattr
int nx_tcgetattr(int,struct termios *);
int nx_tcsetattr(int,int,const struct termios *);
int tcflow(int,int);

typedef unsigned int speed_t;
#define B0 0u
#define B50 50u
#define B75 75u
#define B110 110u
#define B134 134u
#define B150 150u
#define B200 200u
#define B300 300u
#define B600 600u
#define B1200 1200u
#define B1800 1800u
#define B2400 2400u
#define B4800 4800u
#define B9600 9600u
#define B19200 19200u
#define B38400 38400u
speed_t cfgetispeed(const struct termios *);
speed_t cfgetospeed(const struct termios *);
int cfsetispeed(struct termios *,speed_t);
int cfsetospeed(struct termios *,speed_t);
