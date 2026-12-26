#pragma once
#define IXANY 0x800u
#define ONLCR 4u
#define OCRNL 8u
#define ONLRET 0x20u
#define ECHOCTL 0x200u
#define ECHOKE 0x800u
#define ECHOPRT 0x400u
#define TCOFLUSH 1
#define _POSIX_VDISABLE 0
int daemon(int,int);
struct winsize;
struct termios;
int forkpty(int *,char *,struct termios *,struct winsize *);
