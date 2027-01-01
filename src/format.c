#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>

typedef struct { char *dst; size_t room,total; } Output;
#ifdef NX_STB_FLOAT
#include <stb_sprintf.h>
#include <wchar.h>
#endif
enum Length { FLOAT_LEN, NORMAL, BYTE_LEN, SHORT_LEN, LONG_LEN, WIDE_LEN, SIZE_LEN };

static int reject(int e){errno=e;return -1;}

static int emit(Output *out,const char *text,int fill,size_t n)
{
    if(n>INT_MAX-out->total) return reject(EOVERFLOW);
    size_t amount=n<out->room?n:out->room;
    if(amount){
        if(text) memcpy(out->dst,text,amount);
        else memset(out->dst,fill,amount);
        out->dst+=amount;
        out->room-=amount;
    }
    out->total+=n;
    return 0;
}

static int decimal(const char **p)
{
    int n=0;
    while(**p>='0' && **p<='9'){
        int d=*(*p)++-'0';
        if(n>(INT_MAX-d)/10) return reject(EOVERFLOW);
        n=n*10+d;
    }
    return n;
}

static int render(Output *out,const char *p,va_list ap)
{
    while(*p){
        const char *start=p;
        while(*p && *p!='%') ++p;
        if(emit(out,start,0,(size_t)(p-start))) return -1;
        if(!*p) break;
        ++p;
        if(*p=='%'){
            if(emit(out,p++,0,1)) return -1;
            continue;
        }
        int left=0,zero=0,plus=0,space=0,alt=0;
        for(;;p++){
            if(*p=='-') left=1;
            else if(*p=='0') zero=1;
            else if(*p=='+') plus=1;
            else if(*p==' ') space=1;
            else if(*p=='#') alt=1;
            else break;
        }
        int width,precision=-1;
        if(*p=='*'){
            ++p;
            width=va_arg(ap,int);
            if(width==INT_MIN) return reject(EOVERFLOW);
            if(width<0){left=1;width=-width;}
        }else{
            width=decimal(&p);
            if(width<0) return -1;
        }
        if(*p=='.'){
            ++p;
            if(*p=='*'){
                ++p;
                precision=va_arg(ap,int);
                if(precision<0) precision=-1;
            }else{
                precision=decimal(&p);
                if(precision<0) return -1;
            }
        }
        enum Length len=NORMAL;
        if(*p=='l'){
            ++p;
            len=LONG_LEN;
            if(*p=='l'){++p;len=WIDE_LEN;}
        }else if(*p=='h'){
            ++p;
            len=SHORT_LEN;
            if(*p=='h'){++p;len=BYTE_LEN;}
        }else if(*p=='z' || *p=='t'){++p;len=SIZE_LEN;}
        else if(*p=='j'){++p;len=WIDE_LEN;}
        else if(*p=='L'){++p;len=FLOAT_LEN;}
        char spec=*p;
        if(!spec) return reject(EINVAL);
        ++p;
#ifdef NX_STB_FLOAT
        if(strchr("fFgGeEaA",spec)){
            if(len!=NORMAL && len!=LONG_LEN && len!=FLOAT_LEN) return reject(EINVAL);
            if(width>1048576 || precision>4096) return reject(EOVERFLOW);
            double number=len==FLOAT_LEN?(double)va_arg(ap,long double):va_arg(ap,double);
            char fmt[16],*q=fmt;
            *q++='%';
            if(left) *q++='-';
            if(zero) *q++='0';
            if(plus) *q++='+';
            if(space) *q++=' ';
            if(alt) *q++='#';
            *q++='*';
            *q++='.';
            *q++='*';
            *q++=spec=='F'?'f':spec;
            *q=0;
            if(precision<0) precision=6;
            int cap=width+precision+512;
            char *formatted=malloc((size_t)cap);
            if(!formatted) return -1;
            int n=stbsp_snprintf(formatted,cap,fmt,width,precision,number);
            int rc=n<0 || n>=cap?reject(EOVERFLOW):emit(out,formatted,0,(size_t)n);
            free(formatted);
            if(rc) return -1;
            continue;
        }
#endif
        /* GNU printf accepts L as an alias for ll on integer conversions. */
        if(len==FLOAT_LEN){
            if(!strchr("diouxX",spec)) return reject(EINVAL);
            len=WIDE_LEN;
        }
        char buffer[32],prefix[2];
        const char *text;
        size_t size,head=0,zeros=0;
        if(spec=='s' || spec=='c'){
            zero=0;
#ifdef NX_STB_FLOAT
            if(spec=='c' && len==LONG_LEN){
                mbstate_t state={0};
                size=wcrtomb(buffer,(wchar_t)va_arg(ap,wint_t),&state);
                if(size==(size_t)-1) return -1;
                text=buffer;
            }else
#endif
            if(len!=NORMAL) return reject(EINVAL);
            else if(spec=='c'){
                buffer[0]=(char)va_arg(ap,int);
                text=buffer;
                size=1;
            }else{
                text=va_arg(ap,const char *);
                if(!text) return reject(EINVAL);
                size=precision<0?strlen(text):strnlen(text,(size_t)precision);
                if(size>INT_MAX) return reject(EOVERFLOW);
            }
        }else{
            int decimal_signed=spec=='d' || spec=='i';
            unsigned radix=(spec=='x' || spec=='X' || spec=='p')?16:spec=='o'?8:10;
            unsigned long long number;
            if(decimal_signed){
                long long v;
                if(len==WIDE_LEN || len==SIZE_LEN) v=va_arg(ap,long long);
                else if(len==LONG_LEN) v=va_arg(ap,long);
                else{
                    v=va_arg(ap,int);
                    if(len==BYTE_LEN) v=(signed char)v;
                    if(len==SHORT_LEN) v=(short)v;
                }
                if(v<0) prefix[head++]='-';
                else if(plus || space) prefix[head++]=plus?'+':' ';
                number=v<0?0ULL-(unsigned long long)v:(unsigned long long)v;
            }else if(spec=='p' && len==NORMAL){
                number=(uintptr_t)va_arg(ap,void *);
            }else if(spec=='u' || spec=='o' || spec=='x' || spec=='X'){
                if(len==WIDE_LEN || len==SIZE_LEN) number=va_arg(ap,unsigned long long);
                else if(len==LONG_LEN) number=va_arg(ap,unsigned long);
                else if(len==BYTE_LEN) number=(unsigned char)va_arg(ap,int);
                else if(len==SHORT_LEN) number=(unsigned short)va_arg(ap,int);
                else number=va_arg(ap,unsigned);
            }else return reject(EINVAL);
            if(spec=='p' || (alt && radix==16 && number)){
                prefix[head++]='0';
                prefix[head++]=spec=='X'?'X':'x';
            }
            const char *digits=spec=='X'?"0123456789ABCDEF":"0123456789abcdef";
            char *end=buffer+sizeof buffer;
            char *q=end;
            if(number || precision!=0 || spec=='p'){
                do{
                    *--q=digits[number%radix];
                    number/=radix;
                }while(number);
            }
            size=(size_t)(end-q);
            text=q;
            if(precision>=0){
                zero=0;
                if((size_t)precision>size) zeros=(size_t)precision-size;
            }
            if(alt && radix==8 && !zeros && (!size || *q!='0')) zeros=1;
        }
        size_t need=head+zeros+size;
        size_t pad=(size_t)width>need?(size_t)width-need:0;
        if(zero && !left){zeros+=pad;pad=0;}
        if((!left && emit(out,NULL,' ',pad)) || emit(out,prefix,0,head) ||
           emit(out,NULL,'0',zeros) || emit(out,text,0,size) ||
           (left && emit(out,NULL,' ',pad))) return -1;
    }
    return (int)out->total;
}

int vsnprintf(char *dst,size_t cap,const char *format,va_list ap)
{
    if((cap && !dst) || !format) return reject(EINVAL);
    Output out={dst,cap?cap-1:0,0};
    int rc=render(&out,format,ap);
    if(cap) *out.dst=0;
    return rc;
}

int snprintf(char *dst,size_t cap,const char *format,...)
{
    va_list ap;
    va_start(ap,format);
    int rc=vsnprintf(dst,cap,format,ap);
    va_end(ap);
    return rc;
}

int vfprintf(FILE *s,const char *format,va_list ap)
{
    char local[512];
    va_list first;
    va_copy(first,ap);
    int n=vsnprintf(local,sizeof local,format,first);
    va_end(first);
    if(n<0) return -1;
    if(n>1048576) return reject(EOVERFLOW);
    char *buf=local;
    if((size_t)n>=sizeof local){
        buf=malloc((size_t)n+1);
        if(!buf) return -1;
        if(vsnprintf(buf,(size_t)n+1,format,ap)!=n){
            free(buf);
            return reject(EINVAL);
        }
    }
    size_t written=fwrite(buf,1,(size_t)n,s);
    if(buf!=local) free(buf);
    return written==(size_t)n?n:-1;
}

int fprintf(FILE *s,const char *format,...)
{
    va_list ap;
    va_start(ap,format);
    int rc=vfprintf(s,format,ap);
    va_end(ap);
    return rc;
}

int vprintf(const char *format,va_list ap){return vfprintf(stdout,format,ap);}

int printf(const char *format,...)
{
    va_list ap;
    va_start(ap,format);
    int rc=vprintf(format,ap);
    va_end(ap);
    return rc;
}
