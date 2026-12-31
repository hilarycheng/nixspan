#include "internal.h"
#include <stdint.h>
#include <stdlib.h>

NTSYSAPI PVOID NTAPI RtlCreateHeap(ULONG,PVOID,SIZE_T,SIZE_T,PVOID,PVOID);
NTSYSAPI PVOID NTAPI RtlAllocateHeap(PVOID,ULONG,SIZE_T);
NTSYSAPI PVOID NTAPI RtlReAllocateHeap(PVOID,ULONG,PVOID,SIZE_T);
NTSYSAPI BOOLEAN NTAPI RtlFreeHeap(PVOID,ULONG,PVOID);

static PVOID heap;
static LONG64 live;

size_t rt_heap_live(void){return (size_t)InterlockedCompareExchange64(&live,0,0);}

static void *allocate(size_t n,ULONG flags)
{
    if(n<=PTRDIFF_MAX){
        if(!heap) heap=RtlCreateHeap(HEAP_GROWABLE,NULL,0,0,NULL,NULL);
        void *p=heap?RtlAllocateHeap(heap,flags,n?n:1):NULL;
        if(p){
            InterlockedIncrement64(&live);
            return p;
        }
    }
    errno=ENOMEM;
    return NULL;
}

void *malloc(size_t n){return allocate(n,0);}

void *calloc(size_t count,size_t size)
{
    if(size && count>SIZE_MAX/size){
        errno=ENOMEM;
        return NULL;
    }
    return allocate(count*size,HEAP_ZERO_MEMORY);
}

void free(void *p)
{
    if(p && RtlFreeHeap(heap,0,p)) InterlockedDecrement64(&live);
}

void *realloc(void *p,size_t n)
{
    if(!p) return malloc(n);
    if(!n){
        free(p);
        return NULL;
    }
    void *q=n<=PTRDIFF_MAX?RtlReAllocateHeap(heap,0,p,n):NULL;
    if(!q) errno=ENOMEM;
    return q;
}

void *reallocarray(void *p,size_t count,size_t size)
{
    if(size && count>PTRDIFF_MAX/size){
        errno=ENOMEM;
        return NULL;
    }
    return realloc(p,count*size);
}
