#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

/* Byte-oriented conversions used by the cross-built clients. */
typedef struct {
    FILE *file;
    const unsigned char *text;
    size_t used;
    int ch;
} Source;

static void advance(Source *src)
{
    src->used++;
    src->ch=src->file?fgetc(src->file):src->text[src->used];
    if(!src->file && !src->ch) src->ch=EOF;
}

static int scan(Source *src,const char *fmt,va_list ap)
{
    int assigned=0;
    while(*fmt){
        if(isspace(*fmt)){
            while(isspace(src->ch)) advance(src);
            fmt++;
            continue;
        }
        if(*fmt!='%' || fmt[1]=='%'){
            if(src->ch==EOF) return assigned?assigned:EOF;
            if(src->ch!=*fmt) break;
            advance(src);
            fmt+=*fmt=='%'?2:1;
            continue;
        }
        fmt++;
        int skip=*fmt=='*';
        if(skip) fmt++;
        size_t width=0;
        while(isdigit(*fmt)){
            unsigned d=*fmt++-'0';
            if(width>(SIZE_MAX-d)/10){errno=EOVERFLOW;return assigned;}
            width=10*width+d;
        }
        int length=0;
        if(*fmt=='h'){fmt++;length=-1;if(*fmt=='h'){fmt++;length=-2;}}
        else if(*fmt=='l'){fmt++;length=1;if(*fmt=='l'){fmt++;length=2;}}
        else if(*fmt && strchr("zjt",*fmt)){fmt++;length=2;}
        int c=*fmt;
        if(!c) break;
        fmt++;
        if(!width) width=c=='c'?1:SIZE_MAX;
        if(c!='c' && c!='[' && c!='n') while(isspace(src->ch)) advance(src);
        if(src->ch==EOF && c!='n') return assigned?assigned:EOF;
        if(!length && (c=='s' || c=='c' || c=='[')){
            unsigned char set[256]={0};
            int invert=0;
            if(c=='['){
                if(*fmt=='^'){invert=1;fmt++;}
                if(*fmt==']'){set[']']=1;fmt++;}
                while(*fmt && *fmt!=']'){
                    unsigned first=(unsigned char)*fmt++,last=first;
                    if(*fmt=='-' && fmt[1] && fmt[1]!=']' && (unsigned char)fmt[1]>=first){
                        last=(unsigned char)fmt[1];fmt+=2;
                    }
                    for(unsigned j=first;j<=last;j++) set[j]=1;
                }
                if(!*fmt) break;
                fmt++;
            }
            size_t n=0;
            if(src->ch==EOF || (c=='[' && set[src->ch]==invert)) break;
            char *dst=skip?NULL:va_arg(ap,char *);
            while(n<width && src->ch!=EOF &&
                  (c=='c' || (c=='s'?!isspace(src->ch):set[src->ch]!=invert))){
                if(dst) dst[n]=(char)src->ch;
                n++;
                advance(src);
            }
            if(!n) break;
            if(dst){
                if(c!='c') dst[n]=0;
                assigned++;
            }
            continue;
        }
        if(!strchr("diuoxXn",c)){errno=ENOTSUP;break;}
        uint64_t v=0;
        if(c=='n') v=src->used;
        else{
            int neg=src->ch=='-';
            if(neg || src->ch=='+'){advance(src);width--;}
            unsigned base=c=='o'?8:c=='x'||c=='X'?16:10;
            int digits=0;
            if(width && src->ch=='0' && (base==16 || c=='i')){
                advance(src);
                width--;
                digits=1;
                if(width && (src->ch=='x' || src->ch=='X')){
                    advance(src);
                    width--;
                    digits=0;
                    base=16;
                }else if(c=='i') base=8;
            }
            while(width && isxdigit(src->ch)){
                unsigned d=isdigit(src->ch)?src->ch-'0':tolower(src->ch)-'a'+10;
                if(d>=base) break;
                if(v>(UINT64_MAX-d)/base){errno=ERANGE;return assigned;}
                v=v*base+d;
                digits=1;
                advance(src);
                width--;
            }
            if(!digits) break;
            if(neg) v=0-v;
        }
        if(skip) continue;
#define STORE(T) do { *va_arg(ap,T *)=(T)v; } while(0)
#define SAVE(T) do { if(c=='d'||c=='i'||c=='n') STORE(signed T); else STORE(unsigned T); } while(0)
        switch(length){
        case -2: SAVE(char);break;
        case -1: SAVE(short);break;
        case 1: SAVE(long);break;
        case 2: SAVE(long long);break;
        default: SAVE(int);break;
        }
#undef SAVE
#undef STORE
        if(c!='n') assigned++;
    }
    return assigned;
}

int vsscanf(const char *s,const char *fmt,va_list ap)
{
    Source src={.text=(const unsigned char *)s,.ch=*s?(unsigned char)*s:EOF};
    return scan(&src,fmt,ap);
}

int fscanf(FILE *file,const char *fmt,...)
{
    Source src={.file=file,.ch=fgetc(file)};
    va_list ap;
    va_start(ap,fmt);
    int rc=scan(&src,fmt,ap);
    va_end(ap);
    if(src.ch!=EOF) ungetc(src.ch,file);
    return rc;
}

int sscanf(const char *s,const char *fmt,...)
{
    va_list ap;
    va_start(ap,fmt);
    int rc=vsscanf(s,fmt,ap);
    va_end(ap);
    return rc;
}
