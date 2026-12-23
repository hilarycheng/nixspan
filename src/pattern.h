#pragma once
#include <ctype.h>
#include <stddef.h>
#include <string.h>

/* Consume one UTF-8 scalar. Treat an invalid byte as a distinct opaque symbol.
 * A truncated sequence never advances beyond the terminating NUL. */
static inline int symbol(const char **text)
{
    const unsigned char *p=(const unsigned char *)*text;
    unsigned c=*p++;
    if(!c) return 0;
    ++*text;
    if(c<128) return (int)c;
    int bad=0x110000+(int)c;
    if(c<0xc2 || c>0xf4) return bad;
    unsigned n=c<0xe0?1:c<0xf0?2:3;
    unsigned v=c&(0x3f>>n);
    for(unsigned i=0;i<n;i++){
        if((p[i]&0xc0)!=0x80) return bad;
        v=(v<<6)|(p[i]&63);
    }
    if((n==2 && v<0x800) || (n==3 && v<0x10000) ||
       (v>=0xd800 && v<=0xdfff) || v>0x10ffff) return bad;
    *text+=n;
    return (int)v;
}

static inline int named_class(const char **text,int c)
{
    const char *p=*text+2;
    size_t n=0;
    while(n<6 && islower(p[n])) ++n;
    if(p[n]!=':' || p[n+1]!=']') return -1;
    *text=p+n+2;
    int alnum=isalpha(c) || isdigit(c);
#define CLASS(name,expr) if(n==sizeof(name)-1 && !memcmp(p,name,n)) return (expr)
    CLASS("alpha",isalpha(c));
    CLASS("alnum",alnum);
    CLASS("blank",isblank(c));
    CLASS("cntrl",iscntrl(c));
    CLASS("digit",isdigit(c));
    CLASS("graph",c>=33 && c<=126);
    CLASS("lower",islower(c));
    CLASS("print",c>=32 && c<=126);
    CLASS("punct",c>=33 && c<=126 && !alnum);
    CLASS("space",isspace(c));
    CLASS("upper",isupper(c));
    CLASS("xdigit",isxdigit(c));
#undef CLASS
    return -1;
}

/* The caller consumed '['. Return -1 for a malformed bracket expression. */
static inline int bracket(const char **text,int c,int glob,int fold)
{
    const char *p=*text;
    int neg=*p=='^' || (glob && *p=='!');
    p+=neg;
    int hit=0;
    do{
        if(!*p) return -1;
        if(*p=='[' && p[1]==':'){
            const char *start=p;
            int ok=named_class(&p,c);
            if(ok<0) return -1;
            if(fold && !ok) ok=named_class(&start,isupper(c)?tolower(c):toupper(c));
            hit|=ok;
            continue;
        }
        if(glob==1 && *p=='\\' && p[1]) ++p;
        int a=symbol(&p),b=a;
        if(*p=='-' && p[1] && p[1]!=']'){
            ++p;
            if(glob==1 && *p=='\\' && p[1]) ++p;
            b=symbol(&p);
            if(b<a) return -1;
        }
        int alt=fold?(isupper(c)?tolower(c):toupper(c)):c;
        hit|=(a<=c && c<=b) || (a<=alt && alt<=b);
    }while(*p!=']');
    *text=p+1;
    return hit!=neg;
}
