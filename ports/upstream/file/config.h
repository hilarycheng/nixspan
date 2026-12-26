#pragma once
#include_next <config.h>
#include <sys/select.h>
#undef VERSION
#define VERSION "5.48"
#define MAGIC "embedded magic.mgc"
#define HAVE_GETOPT_LONG 1
#define HAVE_GETLINE 1
#define HAVE_SETLOCALE 1
#define HAVE_STRUCT_STAT_ST_RDEV 1
#define HAVE_SYS_PARAM_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_WCWIDTH 1
#define HAVE_MBRTOWC 1
#define HAVE_MBRLEN 1
#define HAVE_FSEEKO 1
#define HAVE_TM_ISDST 1
#define HAVE_TIMEGM 1
#define HAVE_GMTIME_R 1
#define HAVE_LOCALTIME_R 1
#define HAVE_STRERROR 1
#define HAVE_STRTOULL 1
#define HAVE_STRTOLL 1
#define HAVE_INTTYPES_H 1
#define HAVE_DECL_DAYLIGHT 1
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8
#define SIZEOF_TIME_T 8
#define SIZEOF_SIZE_T 8
#define HAVE_FORK 0
#define HAVE_DPRINTF 1
#define HAVE_ASPRINTF 1
#define HAVE_VASPRINTF 1
#undef HAVE_PREAD
#define isunordered __builtin_isunordered
#define isgreater __builtin_isgreater
#define isless __builtin_isless
