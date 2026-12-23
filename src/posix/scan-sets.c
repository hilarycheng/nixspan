#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>

/* Bounded %[ conversions with literal byte sets separated by whitespace. */
int nx_scan_sets(const char *input,const char *format,...)
{
    va_list ap;
    va_start(ap,format);
    int count=0;
    while(*format){
        if(isspace((unsigned char)*format)){
            while(isspace((unsigned char)*input)) input++;
            format++;
            continue;
        }
        if(*format++!='%') goto unsupported;
        unsigned width=0;
        while(isdigit((unsigned char)*format)){
            unsigned digit=*format++-'0';
            if(width>(INT_MAX-digit)/10) goto unsupported;
            width=width*10+digit;
        }
        if(!width || *format++!='[') goto unsupported;
        int invert=*format=='^';
        format+=invert;
        const char *end=strchr(format+(*format==']'),']');
        if(!end || memchr(format,'-',end-format)) goto unsupported;
        unsigned n=0;
        while(n<width && input[n] &&
              (memchr(format,(unsigned char)input[n],end-format)!=NULL)!=invert) n++;
        if(!n){
            if(!count && !*input) count=-1;
            break;
        }
        char *dst=va_arg(ap,char *);
        memcpy(dst,input,n);
        dst[n]=0;
        input+=n;
        count++;
        format=end+1;
    }
    va_end(ap);
    return count;
unsupported:
    va_end(ap);
    errno=ENOTSUP;
    return -1;
}
