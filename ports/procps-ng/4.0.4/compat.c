#include <config.h>
#include <inttypes.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

const char *nx_applet=NX_NAME;

/* Decimal conversions used by process selection and signal formatting. */
int sscanf(const char *input,const char *format,...)
{
    if(!strcmp(format,"%d")){
        char *end;
        errno=0;
        long value=strtol(input,&end,10);
        if(input==end || errno) return 0;
        va_list ap;
        va_start(ap,format);
        *va_arg(ap,int *)=(int)value;
        va_end(ap);
        return 1;
    }
    if(strcmp(format,"%" PRIu64)){errno=ENOTSUP;return -1;}
    char *end;
    errno=0;
    uint64_t number=strtoull(input,&end,10);
    if(end==input || errno) return 0;
    va_list ap;
    va_start(ap,format);
    *va_arg(ap,uint64_t *)=number;
    va_end(ap);
    return 1;
}
