#pragma once
#include <pwd.h>
/* getpwuid returns the fixed installation identity without an open database. */
#define endpwent() ((void)0)
#define GETGROUPS_T gid_t
#define STDC_HEADERS 1
#define HAVE_UNISTD_H 1
#define HAVE_GETCWD 1
#define HAVE_GETOPT_LONG 1
#define HAVE_PWD_H 1
#define HAVE_GETPWUID 1
#define HAVE_GETPWNAM 1
#define HAVE_GETPW_DECLS 1
#define HAVE_STDLIB_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_EACCESS 1
#define eaccess access
#define PACKAGE "which"
#define VERSION "2.21"
