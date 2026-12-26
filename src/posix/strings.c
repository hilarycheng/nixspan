#include <string.h>
#include <stdlib.h>

/* C and C.UTF-8 both use byte order for collation. */
int strcoll(const char *a,const char *b){return strcmp(a,b);}
double atof(const char *s){return strtod(s,NULL);}

void *mempcpy(void *restrict to,const void *restrict from,size_t bytes)
{
    return (char *)memcpy(to,from,bytes)+bytes;
}

char *stpcpy(char *restrict to,const char *restrict from)
{
    size_t n=strlen(from);
    memcpy(to,from,n+1);
    return to+n;
}

char *strsep(char **restrict cursor,const char *restrict delimiters)
{
    char *start=*cursor;
    if(!start) return NULL;
    char *end=start+strcspn(start,delimiters);
    if(*end){
        *end=0;
        *cursor=end+1;
    }else *cursor=NULL;
    return start;
}

char *strtok_r(char *restrict s,const char *restrict delimiters,char **restrict context)
{
    if(!s) s=*context;
    if(!s) return NULL;
    s+=strspn(s,delimiters);
    if(!*s){*context=s;return NULL;}
    *context=s+strcspn(s,delimiters);
    if(**context) *(*context)++=0;
    return s;
}

char *strtok(char *restrict s,const char *restrict delimiters)
{
    static char *next;
    return strtok_r(s,delimiters,&next);
}
