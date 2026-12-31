#pragma once
struct winsize {
    unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel;
};
#define TIOCGWINSZ 0x5413UL
#define FIONBIO 0x5421UL
#define FIOCLEX 0x5451UL
#define FIONREAD 0x541bUL
int ioctl(int fd,unsigned long request,...);
