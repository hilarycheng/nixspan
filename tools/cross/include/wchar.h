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
size_t wcslen(const wchar_t *);
int wcscmp(const wchar_t *,const wchar_t *);
wchar_t *wcschr(const wchar_t *,wchar_t);
size_t mbstowcs(wchar_t *,const char *,size_t);
size_t wcstombs(char *,const wchar_t *,size_t);
int mblen(const char *,size_t);
int mbtowc(wchar_t *,const char *,size_t);
int wctomb(char *,wchar_t);
