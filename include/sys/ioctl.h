#pragma once
struct winsize {
    unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel;
};
#define TIOCGWINSZ 0x5413UL
#define FIONREAD 0x541bUL
int ioctl(int fd,unsigned long request,...);
