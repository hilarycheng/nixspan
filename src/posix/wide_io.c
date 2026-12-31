#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

wint_t fgetwc(FILE *stream)
{
    mbstate_t state={0};
    for(;;){
        int c=fgetc(stream);
        if(c==EOF){
            if(!mbsinit(&state)) errno=EILSEQ;
            return WEOF;
        }
        char byte=(char)c;
        wchar_t wc;
        size_t n=mbrtowc(&wc,&byte,1,&state);
        if(n==(size_t)-1) return WEOF;
        if(n!=(size_t)-2) return (wint_t)wc;
    }
}

wint_t fputwc(wchar_t wc,FILE *stream)
{
    mbstate_t state={0};
    char buf[4];
    size_t size=wcrtomb(buf,wc,&state);
    return size==(size_t)-1 || fwrite(buf,1,size,stream)!=size?WEOF:(wint_t)wc;
}

wint_t getwc(FILE *stream){return fgetwc(stream);}
wint_t putwc(wchar_t c,FILE *stream){return fputwc(c,stream);}
wint_t getwchar(void){return fgetwc(stdin);}
wint_t putwchar(wchar_t c){return fputwc(c,stdout);}

int fputws(const wchar_t *s,FILE *out)
{
    for(;*s;s++) if(fputwc(*s,out)==WEOF) return EOF;
    return 0;
}

wchar_t *wcspbrk(const wchar_t *s,const wchar_t *set)
{
    for(;*s;s++) if(wcschr(set,*s)) return (wchar_t *)s;
    return NULL;
}

wchar_t *wcsdup(const wchar_t *s)
{
    size_t size=(wcslen(s)+1)*sizeof *s;
    wchar_t *copy=malloc(size);
    return copy?memcpy(copy,s,size):NULL;
}
