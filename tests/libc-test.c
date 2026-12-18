#include <string.h>
#include <stdlib.h>
#include <errno.h>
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

int main(int argc,char **argv)
{
    (void)argc;(void)argv;
    int rc=strings();
    if(rc) return rc;
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            rc=batch(which);
            if(rc) return rc;
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    return publish(&samples);
}
