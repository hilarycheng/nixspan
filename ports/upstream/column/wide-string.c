#include <wchar.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

wchar_t *wcspbrk(const wchar_t *s,const wchar_t *set)
{
    for(;*s;s++) if(wcschr(set,*s)) return (wchar_t *)s;
    return NULL;
}

wchar_t *wcstok(wchar_t *s,const wchar_t *sep,wchar_t **state)
{
    if(!s) s=*state;
    if(!s) return NULL;
    while(*s && wcschr(sep,*s)) s++;
    wchar_t *end=wcspbrk(s,sep);
    if(end) *end++=0;
    *state=end;
    return *s?s:NULL;
}

wchar_t *wcsdup(const wchar_t *s)
{
    size_t size=(wcslen(s)+1)*sizeof *s;
    wchar_t *copy=malloc(size);
    return copy?memcpy(copy,s,size):NULL;
}

int fputws(const wchar_t *s,FILE *out)
{
    for(;*s;s++) if(fputwc(*s,out)==WEOF) return EOF;
    return 0;
}
