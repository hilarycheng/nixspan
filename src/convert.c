#include <stdlib.h>
#include <limits.h>
#include <errno.h>
#include <unistd.h>

typedef unsigned long long U;

static void swap_item(unsigned char *a,unsigned char *b,size_t size)
{
    while(size--){
        unsigned char t=*a;
        *a++=*b;
        *b++=t;
    }
}

/* In-place heapsort bounds stack usage even for already sorted directories. */
void qsort(void *base,size_t count,size_t size,int (*compare)(const void *,const void *))
{
    unsigned char *a=base;
    size_t start=count/2;
    while(count>1){
        if(start) --start;
        else swap_item(a,a+(--count)*size,size);
        size_t root=start;
        while(root<count/2){
            size_t child=root*2+1;
            if(child+1<count && compare(a+child*size,a+(child+1)*size)<0) ++child;
            if(compare(a+root*size,a+child*size)>=0) break;
            swap_item(a+root*size,a+child*size,size);
            root=child;
        }
    }
}

void *bsearch(const void *key,const void *base,size_t count,size_t size,
              int (*compare)(const void *,const void *))
{
    const unsigned char *first=base;
    while(count){
        size_t mid=count/2;
        const unsigned char *item=first+mid*size;
        int order=compare(key,item);
        if(!order) return (void *)item;
        if(order<0) count=mid;
        else{
            first=item+size;
            count-=mid+1;
        }
    }
    return NULL;
}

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
_Noreturn void abort(void){_exit(134);}
long long llabs(long long n){return n<0?-n:n;}
