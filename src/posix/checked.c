/* Keep object bounds at the call site. For an unknown object size the
   package must still respect the original C destination-size contract. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char *nx_strcpy(char *d,size_t capacity,const char *s)
{
    size_t len=strnlen(s,capacity);
    if(len==capacity) abort();
    return memcpy(d,s,len+1);
}

char *nx_strncpy(char *d,size_t capacity,const char *s,size_t n)
{
    if(n>capacity) abort();
    size_t len=strnlen(s,n);
    if(len) memcpy(d,s,len);
    if(len<n) memset(d+len,0,n-len);
    return d;
}

char *nx_strncat(char *d,size_t capacity,const char *s,size_t n)
{
    size_t used=strnlen(d,capacity);
    if(used==capacity) abort();
    size_t room=capacity-used;
    size_t len=strnlen(s,n<room?n:room);
    if(len==room) abort();
    if(len) memcpy(d+used,s,len);
    d[used+len]=0;
    return d;
}

int nx_vsprintf(char *d,size_t capacity,const char *fmt,va_list ap)
{
    int n=vsnprintf(d,capacity,fmt,ap);
    if(n>=0 && (size_t)n>=capacity) abort();
    return n;
}

int nx_sprintf(char *d,size_t capacity,const char *fmt,...)
{
    va_list ap;
    va_start(ap,fmt);
    int n=nx_vsprintf(d,capacity,fmt,ap);
    va_end(ap);
    return n;
}

void bcopy(const void *s,void *d,size_t n){memmove(d,s,n);}

int vasprintf(char **out,const char *fmt,va_list ap)
{
    if(!out){errno=EINVAL;return -1;}
    *out=NULL;
    va_list measure;
    va_copy(measure,ap);
    int len=vsnprintf(NULL,0,fmt,measure);
    va_end(measure);
    if(len<0) return -1;
    size_t capacity=(size_t)len+1;
    char *text=malloc(capacity);
    if(!text) return -1;
    if(vsnprintf(text,capacity,fmt,ap)!=len){
        free(text);
        errno=EINVAL;
        return -1;
    }
    *out=text;
    return len;
}

int asprintf(char **out,const char *fmt,...)
{
    va_list ap;
    va_start(ap,fmt);
    int n=vasprintf(out,fmt,ap);
    va_end(ap);
    return n;
}

int dprintf(int fd,const char *fmt,...)
{
    char *text;
    va_list ap;
    va_start(ap,fmt);
    int n=vasprintf(&text,fmt,ap);
    va_end(ap);
    if(n<0) return -1;
    for(int done=0;done<n;){
        ssize_t written=write(fd,text+done,(size_t)(n-done));
        if(written<0 && errno==EINTR) continue;
        if(written<=0){
            int saved=written<0?errno:EIO;
            free(text);
            errno=saved;
            return -1;
        }
        done+=(int)written;
    }
    free(text);
    return n;
}
