#include <stdlib.h>
#include <limits.h>
#include <errno.h>
#include <unistd.h>

typedef unsigned long long U;

static unsigned digit(unsigned char c)
{
    if(c>='0' && c<='9') return c-'0';
    if(c>='A' && c<='Z') return c-'A'+10;
    if(c>='a' && c<='z') return c-'a'+10;
    return 36;
}

static U parse(const char *s,char **end,int base,U maximum,int sign,int *negative)
{
    if(end) *end=(char *)s;
    if(base!=0 && (base<2 || base>36)){errno=EINVAL;return 0;}
    while(*s==' ' || (*s>='\t' && *s<='\r')) ++s;
    *negative=*s=='-';
    if(*s=='+' || *s=='-') ++s;
    if((base==0 || base==16) && s[0]=='0' && (s[1]=='x' || s[1]=='X') &&
       digit((unsigned char)s[2])<16){
        base=16;
        s+=2;
    }
    if(!base) base=*s=='0'?8:10;
    const char *start=s;
    U limit=maximum+(sign && *negative?1u:0u);
    unsigned radix=(unsigned)base;
    U cutoff=limit/radix,tail=limit%radix,value=0;
    int overflow=0;
    for(;;s++){
        unsigned d=digit((unsigned char)*s);
        if(d>=radix) break;
        if(value>cutoff || (value==cutoff && d>tail)) overflow=1;
        else value=value*radix+d;
    }
    if(end && s!=start) *end=(char *)s;
    if(overflow){errno=ERANGE;return limit;}
    return !sign && *negative?0ULL-value:value;
}

long long strtoll(const char *s,char **end,int base)
{
    int neg=0;
    U n=parse(s,end,base,LLONG_MAX,1,&neg);
    if(n>(U)LLONG_MAX) return LLONG_MIN;
    return neg?-(long long)n:(long long)n;
}

long strtol(const char *s,char **end,int base)
{
    int neg=0;
    U n=parse(s,end,base,LONG_MAX,1,&neg);
    if(n>(U)LONG_MAX) return LONG_MIN;
    return neg?-(long)n:(long)n;
}

unsigned long long strtoull(const char *s,char **end,int base)
{
    int neg=0;
    return parse(s,end,base,ULLONG_MAX,0,&neg);
}

unsigned long strtoul(const char *s,char **end,int base)
{
    int neg=0;
    return (unsigned long)parse(s,end,base,ULONG_MAX,0,&neg);
}

int atoi(const char *s){return (int)strtol(s,NULL,10);}
long atol(const char *s){return strtol(s,NULL,10);}
long long atoll(const char *s){return strtoll(s,NULL,10);}
_Noreturn void exit(int code){_exit(code);}
