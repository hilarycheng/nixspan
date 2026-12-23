#pragma once
#include <wchar.h>
#include <wctype.h>
typedef unsigned int char32_t;
#define c32isprint iswprint
#define c32isblank iswblank
#define c32isspace iswspace
#define c32width wcwidth
#define mbszero(state) memset((state),0,sizeof *(state))
#define mbrtoc32(c,s,n,p) mbrtowc((wchar_t *)(c),s,n,p)
static inline wint_t btoc32(int c){return (unsigned)c<128?(wint_t)c:WEOF;}
#define c32rtomb wcrtomb
#define c32tob wctob
#define c32isalnum iswalnum
#define c32tolower towlower
#define c32toupper towupper
