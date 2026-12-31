#include <ctype.h>
#include <strings.h>
#include <libgen.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>

char *strerror(int code)
{
    switch(code){
    case 0: return "Success";
    case EACCES: return "Permission denied";
    case EAGAIN: return "Resource temporarily unavailable";
    case EBADF: return "Bad file descriptor";
    case EBUSY: return "Device or resource busy";
    case ECHILD: return "No child processes";
    case EEXIST: return "File exists";
    case EFAULT: return "Bad address";
    case EILSEQ: return "Invalid byte sequence";
    case EINVAL: return "Invalid argument";
    case EIO: return "Input/output error";
    case EISDIR: return "Is a directory";
    case ELOOP: return "Too many levels of symbolic links";
    case EMFILE: return "Too many open files";
    case ENAMETOOLONG: return "File name too long";
    case ENOLCK: return "No locks available";
    case ENOENT: return "No such file or directory";
    case ENOEXEC: return "Exec format error";
    case ENOMEM: return "Cannot allocate memory";
    case ENOSPC: return "No space left on device";
    case ENOTDIR: return "Not a directory";
    case ENOTEMPTY: return "Directory not empty";
    case ENOTSOCK: return "Socket operation on non-socket";
    case ENOTSUP: return "Operation not supported";
    case EOVERFLOW: return "Value too large for data type";
    case EPIPE: return "Broken pipe";
    case ERANGE: return "Result out of range";
    case ESPIPE: return "Illegal seek";
    default: return "Unknown error";
    }
}

int strerror_r(int code,char *buf,size_t cap)
{
    if(!buf) return EINVAL;
    if(!cap) return ERANGE;
    const char *text=strerror(code);
    size_t n=strlen(text);
    size_t count=n<cap?n:cap-1;
    memcpy(buf,text,count);
    buf[count]=0;
    return count==n?0:ERANGE;
}

#ifdef __clang__
#include <intrin.h>
#else
void __movsb(unsigned char *,const unsigned char *,size_t);
void __stosb(unsigned char *,unsigned char,size_t);
#pragma intrinsic(__movsb,__stosb)
#endif

void *memcpy(void *restrict dest,const void *restrict src,size_t n)
{
    if(n) __movsb(dest,src,n);
    return dest;
}

void *memmove(void *dest,const void *src,size_t n)
{
    volatile unsigned char *d=dest;
    const unsigned char *s=src;
    if(d==s || !n) return dest;
    if((uintptr_t)d-(uintptr_t)s<n){
        while(n){--n;d[n]=s[n];}
    }else{
        __movsb(dest,src,n);
    }
    return dest;
}

void *memset_explicit(void *dest,int c,size_t n)
{
    volatile unsigned char *p=dest;
    for(size_t i=0;i<n;i++) p[i]=(unsigned char)c;
    return dest;
}

void *memset(void *dest,int c,size_t n)
{
#ifdef __clang__
    unsigned char *p=dest;
    for(size_t i=0;i<n;i++) p[i]=(unsigned char)c;
#else
    if(n) __stosb(dest,(unsigned char)c,n);
#endif
    return dest;
}

int memcmp(const void *a,const void *b,size_t n)
{
    const unsigned char *x=a,*y=b;
    for(size_t i=0;i<n;i++) if(x[i]!=y[i]) return x[i]-y[i];
    return 0;
}

void *memchr(const void *p,int c,size_t n)
{
    const unsigned char *s=p;
    for(size_t i=0;i<n;i++) if(s[i]==(unsigned char)c) return (void *)(s+i);
    return NULL;
}

size_t strnlen(const char *s,size_t n)
{
    size_t i=0;
    while(i<n && s[i]) ++i;
    return i;
}

size_t strlen(const char *s){return strnlen(s,SIZE_MAX);}

int strncmp(const char *a,const char *b,size_t n)
{
    for(size_t i=0;i<n;i++){
        int d=(unsigned char)a[i]-(unsigned char)b[i];
        if(d || !a[i]) return d;
    }
    return 0;
}

int strcmp(const char *a,const char *b){return strncmp(a,b,SIZE_MAX);}

char *strchr(const char *s,int c)
{
    do{if(*s==(char)c) return (char *)s;}while(*s++);
    return NULL;
}

char *strrchr(const char *s,int c)
{
    char *last=NULL;
    do{if(*s==(char)c) last=(char *)s;}while(*s++);
    return last;
}

size_t strspn(const char *s,const char *accept)
{
    size_t n=0;
    while(s[n] && strchr(accept,s[n])) ++n;
    return n;
}

size_t strcspn(const char *s,const char *reject)
{
    size_t n=0;
    while(s[n] && !strchr(reject,s[n])) ++n;
    return n;
}

char *strpbrk(const char *s,const char *accept)
{
    s+=strcspn(s,accept);
    return *s?(char *)s:NULL;
}

char *strstr(const char *s,const char *part)
{
    size_t n=strlen(part);
    if(!n) return (char *)s;
    while(*s){
        if(!strncmp(s,part,n)) return (char *)s;
        ++s;
    }
    return NULL;
}

char *strndup(const char *s,size_t n)
{
    size_t len=strnlen(s,n);
    if(len==SIZE_MAX){errno=ENOMEM;return NULL;}
    char *copy=malloc(len+1);
    if(copy){memcpy(copy,s,len);copy[len]=0;}
    return copy;
}

char *strdup(const char *s){return strndup(s,SIZE_MAX);}

static int separator(char c){return c=='/' || c=='\\';}

static size_t strip_slashes(char *path)
{
    size_t n=strlen(path);
    while(n>1 && separator(path[n-1])) path[--n]=0;
    return n;
}

char *basename(char *path)
{
    if(!path || !*path) return ".";
    size_t n=strip_slashes(path);
    if(n==1 && separator(*path)) return path;
    while(n && !separator(path[n-1])) --n;
    return path+n;
}

char *dirname(char *path)
{
    if(!path || !*path) return ".";
    size_t n=strip_slashes(path);
    while(n && !separator(path[n-1])) --n;
    if(!n) return ".";
    while(n>1 && separator(path[n-1])) --n;
    path[n]=0;
    return path;
}

int strncasecmp(const char *a,const char *b,size_t n)
{
    for(size_t i=0;i<n;i++){
        int x=tolower((unsigned char)a[i]),y=tolower((unsigned char)b[i]);
        if(x!=y || !x) return x-y;
    }
    return 0;
}

int strcasecmp(const char *a,const char *b){return strncasecmp(a,b,SIZE_MAX);}

char *strchrnul(const char *s,int c)
{
    while(*s && (unsigned char)*s!=(unsigned char)c) ++s;
    return (char *)s;
}
