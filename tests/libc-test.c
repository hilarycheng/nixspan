#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>
#include <sys/mman.h>
#include "metrics.h"
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)
static Samples samples;
static char source[256],dest[256];
static volatile size_t sink;

static int strings(void)
{
    char a[]="abcdef";
    CHECK(memmove(a+1,a,5)==a+1 && !strcmp(a,"aabcde"));
    CHECK(memmove(a,a+1,5)==a && !strcmp(a,"abcdee"));
    CHECK(memcmp("\xff","a",1)>0 && !strncmp("a","b",0));
    CHECK(strchr(a,0)==a+6 && strrchr(a,'e')==a+5 && strstr(a,"cd")==a+2);
    CHECK(!strstr(a,"longer") && !memchr(a,0,6));
    char *copy=strdup(a);
    CHECK(copy && !strcmp(copy,a));
    free(copy);
    char *p=mmap(NULL,131072,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(p!=MAP_FAILED && !mprotect(p+65536,65536,PROT_NONE));
    char *edge=p+65536-17;
    memset(edge,'a',17);
    CHECK(strnlen(edge,17)==17 && !memchr(edge,0,17));
    copy=strndup(edge,17);
    CHECK(copy && strlen(copy)==17 && !memcmp(copy,edge,17));
    free(copy);
    edge[16]=0;
    CHECK(strlen(edge)==16 && !munmap(p,131072));
    memset(source,'x',sizeof source-1);
    return 0;
}

static int batch(int which)
{
    size_t (*volatile length)(const char *)=strlen;
    void *(*volatile move)(void *,const void *,size_t)=memcpy;
    for(int j=0;j<256;j++){
        if(which) move(dest,source,sizeof dest);
        else sink=length(source);
    }
    CHECK(which?!memcmp(dest,source,sizeof dest):sink==255);
    return 0;
}

static int conversions(void)
{
    char *end;
    const char *bad="  -x";
    CHECK(!strtol(bad,&end,10) && end==bad);
    CHECK(strtol("  -0X2a!",&end,0)==-42 && *end=='!');
    CHECK(strtoul("0778",&end,0)==63 && *end=='8');
    CHECK(strtoul("-1",NULL,10)==ULONG_MAX && strtol("Z",NULL,36)==35);
    errno=0;
    CHECK(strtoll("-9223372036854775808",&end,10)==LLONG_MIN && !*end && !errno);
    CHECK(strtoll("9223372036854775807",NULL,10)==LLONG_MAX && !errno);
    CHECK(strtoull("18446744073709551615",NULL,10)==ULLONG_MAX && !errno);
    CHECK(strtoll("-92233720368547758090x",&end,10)==LLONG_MIN && errno==ERANGE && *end=='x');
    errno=0;
    CHECK(strtoull("18446744073709551616!",&end,10)==ULLONG_MAX && errno==ERANGE && *end=='!');
    errno=0;
    CHECK(strtol("999999999999999999999",NULL,10)==LONG_MAX && errno==ERANGE);
    CHECK(atoi("-123")==-123 && atoll("42")==42);
    return 0;
}

static int numbers(int which)
{
    for(int j=0;j<256;j++){
        if(which) sink=(size_t)strtoull("fedcba9876543210",NULL,16);
        else sink=(size_t)strtoll("1234567890123456",NULL,10);
    }
    CHECK(sink==(which?0xfedcba9876543210ULL:1234567890123456ULL));
    return 0;
}

int main(int argc,char **argv)
{
    (void)argc;(void)argv;
    int rc=strings();
    if(!rc) rc=batch(0);
    if(!rc) rc=batch(1);
    if(!rc) rc=conversions();
    if(rc) return rc;
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            rc=numbers(which);
            if(rc) return rc;
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    return publish(&samples);
}
