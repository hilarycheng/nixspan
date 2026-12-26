#include <string.h>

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
