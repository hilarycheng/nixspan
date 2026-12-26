#pragma once
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <termios.h>

/* These records live in the endpoint's own process. Only size, line mode,
   bytes and a one-use ticket ever cross the local transport. */
enum { NX_NONE, NX_REMOTE, NX_MASTER, NX_SLAVE, NX_OPEN_MAX=32 };
struct terminal {
    int role;
    struct termios mode;
    struct winsize size;
};
extern struct terminal nx_terminals[NX_OPEN_MAX];
int rt_tcp_control(int,int,int,void *,size_t);
int nx_pty_resize(int,const struct winsize *);
