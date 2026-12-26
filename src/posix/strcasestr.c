#include <string.h>

char *strcasestr(const char *s,const char *needle)
{
    size_t len=strlen(needle);
    if(!len) return (char *)s;
    for(;*s;s++) if(!strncasecmp(s,needle,len)) return (char *)s;
    return NULL;
}
