#pragma once
#include <netdb.h>
#include <sys/uio.h>
#include <sys/statvfs.h>
#include <sys/resource.h>
#include <pwd.h>
/* Use the SDK statvfs layout instead of redeclaring the structure. */
#define HAVE_GETRRSETBYNAME 1
#define HAVE_FSTATVFS 1
#define HAVE_SETRLIMIT 1
#define HAVE_REALPATH 1
/* The Nixspan TCP bridge does not implement IP_TOS. Select OpenSSH's
   portability path rather than requesting unsupported traffic classes. */
#define IP_TOS_IS_BROKEN 1
/* monitor_fdpass needs the wire tag. SDK sendmsg rejects control
   messages and recvmsg returns no descriptors on ordinary streams. */
#define SCM_RIGHTS 1
#define ST_RDONLY 1
#define ST_NOSUID 2
#define SO_REUSEADDR 4
#define IXANY 0x800
#define TOSTOP 0x100
#define setpgrp setpgid
#define EPFNOSUPPORT 102
#define S_IFBLK 0060000
#define IPPORT_RESERVED 1024
#define IN_LOOPBACKNET 127
#define ONLCR 4
#define timerclear(t) ((t)->tv_sec=(t)->tv_usec=0)
#define timercmp(a,b,op) ((a)->tv_sec==(b)->tv_sec?(a)->tv_usec op (b)->tv_usec:(a)->tv_sec op (b)->tv_sec)
#define timerisset(t) ((t)->tv_sec || (t)->tv_usec)
#define O_NOCTTY 0
#define SIGSYS 31
#define HAVE_MKDTEMP 1
#define HAVE_SETLINEBUF 1
