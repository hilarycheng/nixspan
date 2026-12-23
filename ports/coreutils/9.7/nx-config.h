#pragma once
/* Native paths accept Windows separators and drives. Keep POSIX I/O below. */
#define _WIN32 1
#include <filename.h>
#undef _WIN32
#define HAVE_DECL___FPENDING 0
#define VERSION "9.7"
#define PACKAGE "coreutils"
#define PACKAGE_NAME "GNU coreutils"
#define PACKAGE_BUGREPORT "bug-coreutils@gnu.org"
#define HAVE_DECL_DIRFD 0
#define O_NOCTTY 0
#define O_NONBLOCK 0
#define PENDING_OUTPUT_N_BYTES 0
int fchdir(int);
#define HAVE_DECL_TTYNAME 1
#define HAVE_DECL_STRNDUP 1
#define HAVE_DECL_GETLOGIN 1
#define HAVE_DECL_GETEUID 1
#define HAVE_DECL_GETUID 1
#define HAVE_DECL_GETPWUID 1
#define HAVE_DECL_GETGRGID 1
#define HAVE_DECL_GETGID 1
#define HAVE_C_BOOL 1
#define HAVE_STDBOOL_H 1
#define HAVE_C_VARARRAYS 1
#define HAVE_C99_STDINT_H 1

#define _GNU_SOURCE 1
#define DEFAULT_POSIX2_VERSION 200112L
#define _FILE_OFFSET_BITS 64
#define GNU_PACKAGE PACKAGE_NAME
#define strtold strtod
#define strtoumax strtoull
#define strtoimax strtoll
#define HAVE_DIRENT_H 1
#define HAVE_STRUCT_STAT_ST_BLOCKS 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_STRING_H 1
#define HAVE_STDLIB_H 1
#define HAVE_LIMITS_H 1
#define HAVE_LONG_LONG_INT 1
#define HAVE_UNSIGNED_LONG_LONG_INT 1
#define HAVE_LCHOWN 1
#define HAVE_DECL_FREE 1
#define HAVE_DECL_MALLOC 1
#define HAVE_DECL_MEMCHR 1
#define HAVE_DECL_REALLOC 1
#define HAVE_DECL_STRSTR 1
#define HAVE_DECL_GETENV 1
#define HAVE_DECL_LSEEK 1
#define HAVE_DECL_STRTOUL 1
#define STDC_HEADERS 1
#define ULONG_MAX_LT_ULLONG_MAX 1
#define HAVE_WCHAR_T 1
#define HAVE_WINT_T 1
#define HAVE_MBSTATE_T 1
#define HAVE_TERMIOS_H 1
#define HAVE_SYS_IOCTL_H 1
#define HAVE_ISWCNTRL 1
#define HAVE_FCNTL_H 1
#define HAVE_FSTAT 1
#define HAVE_STRUCT_TIMESPEC 1
#define HAVE_STRERROR 1
#define HAVE_DECL_STRERROR 1
#define HAVE_DECL_STRTOULL 1
#define HAVE_DECL_STRTOUMAX 1
#define HAVE_DECL_STRTOIMAX 1
/* savewd needs a real directory handle for fchdir. For FTS use the
   upstream fallback to full paths: Nixspan rejects openat(fd, ".."). */
#ifdef NX_SAVEWD
# define O_SEARCH O_DIRECTORY
#else
# define O_SEARCH 0
#endif
#define S_TYPEISSHM(s) 0
#define S_TYPEISTMO(s) 0
#define _GL_ATTRIBUTE_SPEC_PRINTF_SYSTEM printf
#define HAVE_DECL_STRERROR_R 0
#define HAVE_DECL_GETOPT 1
#define HAVE_DECL_GETOPT_LONG 1
#define PACKAGE_URL "https://www.gnu.org/software/coreutils/"
#include <c++defs.h>
#define unreachable() __builtin_unreachable()
#define EOPNOTSUPP ENOTSUP
#define FLEXIBLE_ARRAY_MEMBER
#define S_IRWXU 0700
#define S_IRWXG 0070
#define S_IRWXO 0007
#define HAVE_MALLOC_POSIX 1
#define HAVE_REALLOC_POSIX 1
#define HAVE_CALLOC_POSIX 1
#define HAVE_DECL_STPCPY 0
#define HAVE_WCHAR_H 1
#define HAVE_WCTYPE_H 1
#define HAVE_MBRTOWC 1
#define HAVE_MBSINIT 1
#define HAVE_ISWPRINT 1
#define HAVE_GETOPT_H 1
#define HAVE_DECL_STRDUP 1
#define HAVE_STRDUP 1
#define HAVE_STRNDUP 1
#define HAVE_GETOPT_LONG 1
#define HAVE_WORKING_O_NOFOLLOW 0
#define HAVE_STRUCT_STAT_ST_MTIM_TV_NSEC 1
#define HAVE_DECL_GETC_UNLOCKED 0
#define HAVE_DECL_FPUTS_UNLOCKED 0
#define GNULIB_XALLOC 1
#define HAVE_ALLOCA 1
#define GNULIB_MALLOC_POSIX 1
#define GNULIB_CALLOC_POSIX 1
#define GNULIB_REALLOC_POSIX 1
#define HAVE_DECL_FGETS_UNLOCKED 0
#define HAVE_DECL_FWRITE_UNLOCKED 0
#define HAVE_DECL_FREAD_UNLOCKED 0
#define HAVE_DECL_FFLUSH_UNLOCKED 0
#define HAVE_DECL_FERROR_UNLOCKED 0
#define HAVE_DECL_FEOF_UNLOCKED 0
#define HAVE_DECL_PUTC_UNLOCKED 0
#define HAVE_DECL_FPUTC_UNLOCKED 0
#define GNULIB_XALLOC_DIE 1
#define GNULIB_DIRNAME 1
#define O_BINARY 0
#define HOST_OPERATING_SYSTEM "Nixspan"
#define IXANY 0x800u
#include <arg-nonnull.h>
#include <getopt.h>
#include <sys/types.h>
#include <dirent.h>
int dirfd(DIR *);
char *stpcpy(char *,const char *);
void *memrchr(const void *,int,size_t);
void *rawmemchr(const void *,int);
int fchmodat(int,const char *,mode_t,int);
#define _GL_ATTRIBUTE_FORMAT_PRINTF_STANDARD(a,b) __attribute__((format(printf,a,b)))
#define S_IRWXUGO 0777
#define S_ISCTG(m) 0
#define S_ISDOOR(m) 0
#define S_ISMPB(m) 0
#define S_ISMPC(m) 0
#define S_ISMPX(m) 0
#define S_ISNWK(m) 0
#define S_ISPORT(m) 0
#define S_ISWHT(m) 0
#define S_TYPEISMQ(s) 0
#define S_TYPEISSEM(s) 0
#define SETLOCALE_NULL_MAX 128
#define ETXTBSY 26
int setlocale_null_r(int,char *,size_t);
const char *getprogname(void);
int getpagesize(void);
ssize_t copy_file_range(int,off_t *,int,off_t *,size_t,int);
#define GNULIB_CHOWNAT 1
#define PROMOTED_MODE_T unsigned int
#define GNULIB_FD_SAFER_FLAG 1
int fchownat(int,const char *,uid_t,gid_t,int);
#define HAVE_SETHOSTNAME 1
#define GNULIB_FILENAMECAT 1
#define HAVE_FSTATAT 1
#define HAVE_FDOPENDIR 1
#define HAVE_GETCWD 1
#define GNULIB_FDUTIMENSAT 1
#define strcoll strcmp
#define mbszero(state) memset((state),0,sizeof *(state))
#define _IONBF 4
#define _IOLBF 2
#define _IOFBF 1
void *mempcpy(void *,const void *,size_t);
typedef struct tm_zone *timezone_t;
#include <stdio.h>
int setvbuf(FILE *,char *,int,size_t);
#define fseeko fseek
#define IOPOLL_USES_POLL 1
int getgroups(int,gid_t *);
#define GNULIB_XGETGROUPS 1
#define POLLOUT 4
#define POLLERR 8
#define POLLRDBAND 128
#define GNULIB_FOPEN_SAFER 1
#define GNULIB_OPENAT_SAFER 1
#define _GL_ATTRIBUTE_SPEC_PRINTF_STANDARD printf
#define EAFNOSUPPORT 97
#include <time.h>
#include <sys/nxproc.h>
#define clock nx_process_clock
timezone_t tzalloc(const char *);
void tzfree(timezone_t);
struct tm *localtime_rz(timezone_t,const time_t *,struct tm *);
time_t mktime_z(timezone_t,struct tm *);
int getloadavg(double *,int);
#define S_ISNAM(m) 0
#define S_ISOFD(m) 0
#define S_ISOFL(m) 0
#define ESTALE 116
#define S_IXUGO 0111
#define AT_EACCESS 512
#define GNULIB_PARSE_DATETIME2 1
int lchmod(const char *,mode_t);
int faccessat(int,const char *,int,int);
#define DT_FIFO 1
#define DT_CHR 2
#define DT_BLK 6
#define DT_LNK 10
#define DT_SOCK 12
#define DT_WHT 14
#define SIG2STR_MAX 32
int sig2str(int,char *);
int str2sig(const char *,int *);
char *strsignal(int);
char *strtok(char *,const char *);
typedef off_t off64_t;
#define c32iscntrl iswcntrl
struct lconv {char *decimal_point,*thousands_sep,*grouping;};
struct lconv *localeconv(void);
#define IFTODT(x) (((x)>>12)&15)
typedef long long blksize_t;
#define vzprintf(f,a) vfprintf(stdout,f,a)
#define vfzprintf vfprintf
#define vaszprintf vasprintf
#define btowc(c) ((unsigned)(c)<128?(unsigned)(c):(unsigned)-1)
int nanosleep(const struct timespec *,struct timespec *);
#define _GL_DT_NOTDIR 32
#define HAVE_LOCALE_H 1
#define HAVE_NANOSLEEP 1
#include <wchar.h>
wint_t fgetwc(FILE *);
wint_t fputwc(wchar_t,FILE *);
#define secure_getenv getenv

#include <strings.h>
#define mbscasecmp strcasecmp
#define GNULIB_EXCLUDE_SINGLE_THREAD 1
int strverscmp(const char *,const char *);
int mkostemp(char *,int);
#define GNULIB_AREADLINKAT 1
char *strtok_r(char *,const char *,char **);

#define GNULIB_UNISTR_U8_UCTOMB 1
#define RLIMIT_DATA 2
#define RLIMIT_AS 9
#define pthread_sigmask sigprocmask
#define ETIMEDOUT 110
int execlp(const char *,const char *,...);
int execl(const char *,const char *,...);
size_t strxfrm(char *,const char *,size_t);
#define euidaccess eaccess
void explicit_bzero(void *,size_t);

#define EDQUOT 122
#define HAVE_RENAMEAT 1
#define LINK_FOLLOWS_SYMLINKS 0
#define GNULIB_AREADLINKAT_WITH_SIZE 1
char *canonicalize_file_name(const char *);
int lchmodat(int,const char *,mode_t);
int mknodat(int,const char *,mode_t,dev_t);
int mkfifoat(int,const char *,mode_t);

#define STAT_STATVFS 1
#define HAVE_STRUCT_STATVFS_F_NAMEMAX 1
#define HAVE_STRUCT_STATVFS_F_FSTYPENAME 1
#define STRUCT_STATVFS_F_FSID_IS_INTEGER 1
#define MOUNTED_GETMNTINFO2 1
