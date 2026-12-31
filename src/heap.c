#include "internal.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

/* Only over-aligned blocks need a base pointer. Never inspect memory
   preceding an ordinary heap pointer. Each entry lives in its own block. */
NTSYSAPI VOID NTAPI RtlAcquireSRWLockExclusive(PSRWLOCK);
NTSYSAPI VOID NTAPI RtlReleaseSRWLockExclusive(PSRWLOCK);
typedef struct Aligned {
    struct Aligned *next;
    void *ptr;
    size_t size;
} Aligned;
static SRWLOCK aligned_lock;
static Aligned *aligned[64];
static size_t bucket(void *ptr){return ((uintptr_t)ptr>>5^(uintptr_t)ptr>>16)%64;}

static Aligned *lookup(void *p,int remove)
{
    Aligned **link=&aligned[bucket(p)];
    if(!__atomic_load_n(link,__ATOMIC_ACQUIRE)) return NULL;
    RtlAcquireSRWLockExclusive(&aligned_lock);
    while(*link && (*link)->ptr!=p) link=&(*link)->next;
    Aligned *block=*link;
    if(block && remove) __atomic_store_n(link,block->next,__ATOMIC_RELEASE);
    RtlReleaseSRWLockExclusive(&aligned_lock);
    return block;
}

int posix_memalign(void **out,size_t alignment,size_t size)
{
    if(!out || alignment<sizeof(void *) || (alignment&(alignment-1))) return EINVAL;
    size_t extra=alignment<=16?0:sizeof(Aligned)+alignment-1;
    if(extra>PTRDIFF_MAX || size>PTRDIFF_MAX-extra) return ENOMEM;
    int saved=errno;
    void *p=malloc(extra+(size?size:1));
    errno=saved;
    if(!p) return ENOMEM;
    if(extra){
        Aligned *block=p;
        uintptr_t mask=alignment-1;
        p=(void *)(((uintptr_t)(block+1)+mask)&~mask);
        Aligned **head=&aligned[bucket(p)];
        RtlAcquireSRWLockExclusive(&aligned_lock);
        *block=(Aligned){*head,p,size};
        __atomic_store_n(head,block,__ATOMIC_RELEASE);
        RtlReleaseSRWLockExclusive(&aligned_lock);
    }
    *out=p;
    return 0;
}

void free(void *p)
{
    if(!p) return;
    Aligned *block=lookup(p,1);
    if(RtlFreeHeap(heap,0,block?(void *)block:p)) InterlockedDecrement64(&live);
}

void *realloc(void *p,size_t n)
{
    if(!p) return malloc(n);
    if(!n){
        free(p);
        return NULL;
    }
    Aligned *block=lookup(p,0);
    if(block){
        void *q=malloc(n);
        if(!q) return NULL;
        memcpy(q,p,min(n,block->size));
        free(p);
        return q;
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
