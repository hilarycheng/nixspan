#include <stdlib.h>
#include "util.h"

/* Use the SDK's size_t division check. Win64 unsigned long is only 32 bits. */
void *enreallocarray(int status,void *p,size_t n,size_t size)
{
    void *out=reallocarray(p,n,size);
    if(!out) enprintf(status,"reallocarray: out of memory\n");
    return out;
}

void *ereallocarray(void *p,size_t n,size_t size)
{
    return enreallocarray(1,p,n,size);
}

mode_t parsemode(const char *s,mode_t mode,mode_t mask)
{
    (void)s;(void)mode;(void)mask;
    eprintf("Unix modes are unsupported\n");
}

/* The SDK formatter has no floating point conversions. */
char *humansize(off_t value)
{
    static char out[32];
    unsigned long long size=(unsigned long long)value;
    if(size<1024) snprintf(out,sizeof out,"%llu",size);
    else{
        const char *unit="KMGTPE";
        unsigned long long divisor=1024;
        while(size/divisor>=1024 && unit[1]){divisor*=1024;unit++;}
        unsigned tenths=(unsigned)((size%divisor*10+divisor/2)/divisor);
        snprintf(out,sizeof out,"%llu.%u%c",size/divisor+tenths/10,tenths%10,*unit);
    }
    return out;
}
