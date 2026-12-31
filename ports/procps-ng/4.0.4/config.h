#pragma once
#define NUMA_DISABLE 1
#define HAVE_PROGRAM_INVOCATION_SHORT_NAME 1
extern const char *nx_applet;
#define program_invocation_short_name nx_applet
#define PACKAGE "procps-ng"
#define VERSION "4.0.4"
#define PACKAGE_VERSION VERSION
#define HAVE_LOCALE_H 1
#define HAVE_STDIO_EXT_H 1
#define HAVE_SYS_SYSMACROS_H 1
#define HAVE_STDINT_H 1
#define HAVE_SYS_TYPES_H 1
#define PACKAGE_NAME PACKAGE
#define PACKAGE_STRING PACKAGE " " VERSION
#define HAVE_LANGINFO_H 1
#define O_NOCTTY 0
#define _NSIG NSIG
#define SIGRTMIN NSIG
#define SIGRTMAX NSIG
#define SIGURG 23
#define SIGXCPU 24
#define SIGXFSZ 25
#define SIGVTALRM 26
#define SIGPROF 27
#define SIGSYS 31
#include <time.h>
#define sscanf nx_scan_unsigned
int nx_scan_unsigned(const char *,const char *,...);
int getpagesize(void);
#include <unistd.h>
#undef environ
#define strcoll strcmp
#define ctime nx_ctime
char *nx_ctime(const time_t *);

#ifdef NX_SELECTION
#include "extra.h"
#endif
#ifdef NX_TOP
#include "term/terminal.h"
#endif
