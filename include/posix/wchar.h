#pragma once
#include <stddef.h>
#include <stdint.h>
#include <locale.h>
typedef unsigned int wint_t;
typedef struct { unsigned code; unsigned char left,length; } mbstate_t;
#define WEOF ((wint_t)-1)
int mbsinit(const mbstate_t *);
size_t mbrtowc(wchar_t *,const char *,size_t,mbstate_t *);
size_t mbrlen(const char *,size_t,mbstate_t *);
size_t wcrtomb(char *,wchar_t,mbstate_t *);
size_t mbsrtowcs(wchar_t *,const char **,size_t,mbstate_t *);
size_t wcsrtombs(char *,const wchar_t **,size_t,mbstate_t *);
int wcwidth(wchar_t);
int wcswidth(const wchar_t *,size_t);
size_t wcslen(const wchar_t *);
int wcscmp(const wchar_t *,const wchar_t *);
wchar_t *wcschr(const wchar_t *,wchar_t);
wchar_t *wcsrchr(const wchar_t *,wchar_t);
wchar_t *wcspbrk(const wchar_t *,const wchar_t *);
wchar_t *wcsdup(const wchar_t *);
wchar_t *wcstok(wchar_t *restrict,const wchar_t *restrict,wchar_t **restrict);
long wcstol(const wchar_t *restrict,wchar_t **restrict,int);
size_t mbstowcs(wchar_t *,const char *,size_t);
size_t wcstombs(char *,const wchar_t *,size_t);
int mblen(const char *,size_t);
int mbtowc(wchar_t *,const char *,size_t);
int wctomb(char *,wchar_t);
int wcscoll(const wchar_t *,const wchar_t *);
int wcsncmp(const wchar_t *,const wchar_t *,size_t);
wchar_t *wcsncpy(wchar_t *restrict,const wchar_t *restrict,size_t);
int wmemcmp(const wchar_t *,const wchar_t *,size_t);
wchar_t *wmemmove(wchar_t *,const wchar_t *,size_t);
wchar_t *wmemchr(const wchar_t *,wchar_t,size_t);
wchar_t *wmemset(wchar_t *,wchar_t,size_t);
wchar_t *wmemcpy(wchar_t *restrict,const wchar_t *restrict,size_t);
wint_t btowc(int);
int wctob(wint_t);
wchar_t *nx_wcscpy(wchar_t *,size_t,const wchar_t *);
wchar_t *nx_wcscat(wchar_t *,size_t,const wchar_t *);
#define wcscat(d,s) nx_wcscat((d),__builtin_object_size((d),1),(s))
#define wcscpy(d,s) nx_wcscpy((d),__builtin_object_size((d),1),(s))

struct nx_stream;
wint_t fgetwc(struct nx_stream *);
wint_t fputwc(wchar_t,struct nx_stream *);
wint_t getwc(struct nx_stream *);
wint_t putwc(wchar_t,struct nx_stream *);
wint_t getwchar(void);
wint_t putwchar(wchar_t);
int fputws(const wchar_t *,struct nx_stream *);
