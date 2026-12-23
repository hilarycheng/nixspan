#pragma once
/* Use the unsigned bit-field layout expected by BFD on the MS ABI. */
#include <ansidecl.h>
#undef ENUM_BITFIELD
#define ENUM_BITFIELD(TYPE) unsigned int
#define HAVE_CANONICALIZE_FILE_NAME 1
#define NEED_DECLARATION_CANONICALIZE_FILE_NAME 1
#define sscanf nx_scan_unsigned
#define PACKAGE "binutils"
#define PACKAGE_VERSION "2.47"
#define TARGET "x86_64-w64-mingw32"
#define DEFAULT_STRINGS_ALL 1
#define HAVE_x86_64_pe_vec 1
#define HAVE_x86_64_pei_vec 1
#define SELECT_VECS &x86_64_pe_vec, &x86_64_pei_vec, &x86_64_pe_big_vec
#define DEFAULT_VECTOR x86_64_pe_vec
#define SELECT_ARCHITECTURES &bfd_i386_arch
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRINGS_H 1
#define HAVE_UNISTD_H 1
#define HAVE_FCNTL_H 1
#define HAVE_STDARG_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STRERROR 1
#define HAVE_STPCPY 1
#define HAVE_DECL_STPCPY 1
#define HAVE_DECL_STRSTR 1
#define HAVE_DECL_STRERROR 1
#define HAVE_DECL_GETENV 1
#define HAVE_DECL_MALLOC 1
#define HAVE_DECL_CALLOC 1
#define HAVE_DECL_REALLOC 1
#define HAVE_DECL_FREE 1
#define HAVE_DECL_FPRINTF 1
#define HAVE_DECL_SNPRINTF 1
#define HAVE_DECL_VSNPRINTF 1
#define HAVE_DECL_VASPRINTF 1
#define HAVE_DECL_ASPRINTF 1
#define HAVE_DECL_STRDUP 1
#define HAVE_DECL_STRNLEN 1
#define HAVE_DECL_BASENAME 1
#define HAVE_DECL_GETOPT 1
#define HAVE_DECL_GETOPT_LONG 1
#define HAVE_ALLOCA_H 1
#define HAVE_FSTAT 1
#define SIZEOF_LONG_LONG 8
#define SIZEOF_LONG 4
#define SIZEOF_VOID_P 8
#define SIZEOF_INT 4
#define HAVE_MEMCPY 1
#define HAVE_MEMMOVE 1
#define HAVE_MEMSET 1
#define HAVE_MEMCMP 1
#define HAVE_STRCHR 1
#define HAVE_STRRCHR 1
#define HAVE_STRSTR 1
#define HAVE_STRUCT_STAT_ST_MTIM 1
#define ctime nx_ctime
#define HAVE_ZLIB_H 1
#define ENABLE_CHECKING 0
#define LOCALEDIR "/usr/share/locale"
#define SCNu64 "llu"
#define DEBUGDIR "/usr/lib/debug"
int sscanf(const char *,const char *,...);
#include <time.h>
char *ctime(const time_t *);
