/* Keep the tokenizer in a separate archive member. Some clients supply
   their own implementation while still using the SDK wide string helpers. */
#include <wchar.h>

wchar_t *wcstok(wchar_t *restrict s,const wchar_t *restrict delim,wchar_t **restrict state)
{
    if(!s) s=*state;
    if(!s) return NULL;
    while(*s && wcschr(delim,*s)) s++;
    if(!*s){*state=NULL;return NULL;}
    wchar_t *start=s;
    while(*s && !wcschr(delim,*s)) s++;
    if(*s){
        *s++=0;
        *state=s;
    }else *state=NULL;
    return start;
}
