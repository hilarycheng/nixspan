#include "internal.h"
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>

API NtAllocateVirtualMemory(HANDLE,PVOID *,ULONG_PTR,PSIZE_T,ULONG,ULONG);
API NtFreeVirtualMemory(HANDLE,PVOID *,PSIZE_T,ULONG);
API NtProtectVirtualMemory(HANDLE,PVOID *,PSIZE_T,ULONG,PULONG);

#define SELF ((HANDLE)(LONG_PTR)-1)
#define MASK ((size_t)4095)

typedef struct Range {
    uintptr_t start,end;
    void *base;
    struct Range *next;
} Range;

static Range *ranges;

static ULONG protection(int prot)
{
    if(prot&~(PROT_READ|PROT_WRITE)){
        errno=(prot&PROT_EXEC)?EACCES:EINVAL;
        return 0;
    }
    return prot&PROT_WRITE?PAGE_READWRITE:prot?PAGE_READONLY:PAGE_NOACCESS;
}

static size_t rounded(size_t n)
{
    if(!n || n>PTRDIFF_MAX-MASK){
        errno=n?ENOMEM:EINVAL;
        return 0;
    }
    return (n+MASK)&~MASK;
}

void *mmap(void *hint,size_t n,int prot,int flags,int fd,off_t offset)
{
    (void)hint;
    if(flags!=(MAP_PRIVATE|MAP_ANONYMOUS) || fd!=-1 || offset){
        errno=EINVAL;
        return MAP_FAILED;
    }
    ULONG mode=protection(prot);
    if(!mode || !(n=rounded(n))) return MAP_FAILED;
    Range *r=malloc(sizeof *r);
    if(!r) return MAP_FAILED;
    void *base=NULL;
    if(NtAllocateVirtualMemory(SELF,&base,0,&n,MEM_RESERVE|MEM_COMMIT,mode)<0){
        free(r);
        errno=ENOMEM;
        return MAP_FAILED;
    }
    r->start=(uintptr_t)base;
    r->end=r->start+n;
    r->base=base;
    r->next=ranges;
    ranges=r;
    return base;
}

static Range **find_range(void *p,size_t *n)
{
    uintptr_t a=(uintptr_t)p;
    if(a&MASK){
        errno=EINVAL;
        return NULL;
    }
    *n=rounded(*n);
    if(!*n) return NULL;
    for(Range **link=&ranges;*link;link=&(*link)->next){
        Range *r=*link;
        if(a>=r->start && a<r->end && *n<=r->end-a) return link;
    }
    errno=ENOMEM;
    return NULL;
}

int mprotect(void *p,size_t n,int prot)
{
    ULONG old,mode=protection(prot);
    if(!mode || !find_range(p,&n)) return -1;
    return NtProtectVirtualMemory(SELF,&p,&n,mode,&old)<0?fail(EACCES):0;
}

int munmap(void *p,size_t n)
{
    Range **link=find_range(p,&n);
    if(!link) return -1;
    Range *r=*link;
    uintptr_t a=(uintptr_t)p,b=a+n;
    int whole=a==r->start && b==r->end;
    int release=whole;
    if(whole){
        for(Range *s=ranges;s;s=s->next)
            if(s!=r && s->base==r->base) release=0;
    }
    Range *tail=NULL;
    if(a>r->start && b<r->end){
        tail=malloc(sizeof *tail);
        if(!tail) return -1;
        *tail=*r;
        tail->start=b;
    }
    if(release){
        p=r->base;
        n=0;
    }
    if(NtFreeVirtualMemory(SELF,&p,&n,release?MEM_RELEASE:MEM_DECOMMIT)<0){
        free(tail);
        return fail(EINVAL);
    }
    if(whole){
        *link=r->next;
        free(r);
    }else if(a==r->start) r->start=b;
    else{
        r->end=a;
        if(tail) r->next=tail;
    }
    return 0;
}
