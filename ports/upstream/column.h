#define HAVE_MEMPCPY 1
#include <config.h>
#define HAVE_STRNLEN 1
#include <wchar.h>
/* Disambiguate c.h's fallback function from a parameter in column.c. */
#define errmsg(...) ul_errmsg(__VA_ARGS__)
wchar_t *wcstok(wchar_t *,const wchar_t *,wchar_t **);
wchar_t *wcspbrk(const wchar_t *,const wchar_t *);
wchar_t *wcsdup(const wchar_t *);
int fputws(const wchar_t *,FILE *);
#define putwchar(c) fputwc((c),stdout)
typedef long suseconds_t;
#define HAVE_LANGINFO_H 1
#define sscanf nx_scan_sets
int nx_scan_sets(const char *,const char *,...);
#undef PACKAGE
#define PACKAGE "util-linux"
#define PACKAGE_STRING "util-linux 2.42.4"
#define HAVE_WIDECHAR 1
#define HAVE_PROGRAM_INVOCATION_SHORT_NAME 1
#define program_invocation_short_name "column"
#define _SC_HOST_NAME_MAX 180
typedef unsigned int useconds_t;
int dprintf(int,const char *,...);
