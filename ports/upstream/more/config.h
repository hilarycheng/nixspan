#pragma once
#include_next <config.h>
#include <wchar.h>
#include <alloca.h>
#undef PACKAGE
#define PACKAGE "util-linux"
#define PACKAGE_STRING "util-linux 2.32.1"
#define HAVE_WIDECHAR 1
#define HAVE_PROGRAM_INVOCATION_SHORT_NAME 1
#define program_invocation_short_name "more"
#define HAVE_TERM_H 1
#define HAVE_STRNLEN 1
#define HAVE_LANGINFO_H 1
#define HAVE_SYS_IOCTL_H 1
#define _SC_HOST_NAME_MAX 180
typedef unsigned int useconds_t;
#define HAVE_STRDUP 1
#define HAVE_STRNDUP 1
#define TAB3 0x1800
#define TABDLY TAB3
int tputs(const char *,int,int (*)(int));
int tigetnum(const char *);
int tigetflag(const char *);
char *tigetstr(const char *);

#include <unistd.h>
#include <termios.h>
ssize_t rt_read_tty(int,void *,size_t);
#undef read
static inline ssize_t pager_read(int fd,void *buf,size_t count)
{
    return fd==STDERR_FILENO ? rt_read_tty(fd,buf,count) : nx_read(fd,buf,count);
}
#define read pager_read

/* Translate cbreak to the corresponding Native console input mode. */
static inline int pager_tcsetattr(int fd,int how,const struct termios *mode)
{
    /* Temporary raw input is serviced by the shell and restored on exit. */
    return nx_tcsetattr(fd,(mode->c_lflag&ICANON)?how:TCSAFLUSH,mode);
}
#undef tcsetattr
#define tcsetattr pager_tcsetattr
