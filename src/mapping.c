#include "internal.h"
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>

API NtAllocateVirtualMemory(HANDLE,PVOID *,ULONG_PTR,PSIZE_T,ULONG,ULONG);
API NtFreeVirtualMemory(HANDLE,PVOID *,PSIZE_T,ULONG);
API NtProtectVirtualMemory(HANDLE,PVOID *,PSIZE_T,ULONG,PULONG);
API NtCreateSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,PLARGE_INTEGER,ULONG,ULONG,HANDLE);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
API NtUnmapViewOfSection(HANDLE,PVOID);
API NtFlushVirtualMemory(HANDLE,PVOID *,PSIZE_T,PIO_STATUS_BLOCK);

#define SELF ((HANDLE)(LONG_PTR)-1)
#define MASK ((size_t)4095)
#define GRANULARITY_MASK ((size_t)65535)

typedef struct Range {
    uintptr_t start,end;
    void *base;
    int flags,writable,allocation;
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

/* Git fast-import reserves an unwritten checksum after the last object.
   When it crosses a page boundary, an NT file view cannot cover the tail.
   Copy only this private window and leave the committed suffix zeroed. */
static int private_tail(Range *r,size_t len,ULONG mode,int fd,off_t offset,size_t available)
{
    SIZE_T bytes=rounded(len);
    void *base=NULL;
    if(NtAllocateVirtualMemory(SELF,&base,0,&bytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)<0)
        return fail(ENOMEM);
    for(size_t done=0;done<available;){
        ssize_t got=pread(fd,(char *)base+done,available-done,offset+(off_t)done);
        if(got<=0){
            int error=got?errno:EIO;
            bytes=0;
            NtFreeVirtualMemory(SELF,&base,&bytes,MEM_RELEASE);
            return fail(error);
        }
        done+=(size_t)got;
    }
    ULONG old;
    if(mode!=PAGE_READWRITE && NtProtectVirtualMemory(SELF,&base,&bytes,mode,&old)<0){
        bytes=0;
        NtFreeVirtualMemory(SELF,&base,&bytes,MEM_RELEASE);
        return fail(EACCES);
    }
    r->allocation=1;
    r->base=base;
    r->start=(uintptr_t)base;
    r->end=r->start+bytes;
    return 0;
}

/* Map only an already open descriptor. No name, PID or external mapping
   handle is accepted. Do not extend the file when creating the section.
   NT views start on a 64 KiB boundary even for 4 KiB POSIX offsets. */
static int section_view(Range *r,size_t len,ULONG mode,int fd,off_t offset)
{
    int anon=!!(r->flags&MAP_ANONYMOUS),copy=r->flags==MAP_PRIVATE;
    HANDLE file=NULL,section=NULL;
    LARGE_INTEGER limit={.QuadPart=(LONGLONG)len};
    r->writable=1;
    if(!anon){
        file=rt_file(fd);
        if(!file) return -1;
        int access=fcntl(fd,F_GETFL);
        if(access<0) return -1;
        if((access&O_ACCMODE)==O_WRONLY) return fail(EACCES);
        r->writable=copy || ((access&O_ACCMODE)==O_RDWR && !(access&O_APPEND));
        if(!r->writable && mode==PAGE_READWRITE) return fail(EACCES);
        struct stat st;
        if(fstat(fd,&st)) return -1;
        if(!S_ISREG(st.st_mode)) return fail(ENODEV);
        if(offset>=st.st_size) return fail(EINVAL);
        size_t available=(size_t)(st.st_size-offset);
        if(len>available){
            if(!copy || len-available>MASK+1) return fail(EINVAL);
            if(len>rounded(available)) return private_tail(r,len,mode,fd,offset,available);
            /* The last partial page of a file view already has a zero tail. */
            len=available;
        }
    }
    ULONG maximum=copy?PAGE_WRITECOPY:r->writable?PAGE_READWRITE:PAGE_READONLY;
    ACCESS_MASK rights=SECTION_MAP_READ;
    if(maximum==PAGE_READWRITE) rights|=SECTION_MAP_WRITE;
    NTSTATUS status=NtCreateSection(&section,rights,NULL,anon?&limit:NULL,maximum,SEC_COMMIT,file);
    if(status<0) return fail(status==(NTSTATUS)0xc0000022?EACCES:ENOMEM);
    SIZE_T skip=(SIZE_T)offset&GRANULARITY_MASK;
    SIZE_T bytes=skip+len;
    LARGE_INTEGER pos={.QuadPart=offset-(off_t)skip};
    ULONG view=mode==PAGE_NOACCESS?PAGE_READONLY:copy && mode==PAGE_READWRITE?PAGE_WRITECOPY:mode;
    void *base=NULL;
    /* ViewShare keeps the view present after fork. The last unmap releases it. */
    status=NtMapViewOfSection(section,SELF,&base,0,0,&pos,&bytes,1,0,view);
    NtClose(section);
    if(status<0) return fail(status==(NTSTATUS)0xc0000022?EACCES:ENOMEM);
    r->base=base;
    r->start=(uintptr_t)base+skip;
    r->end=r->start+rounded(len);
    if(skip || mode==PAGE_NOACCESS){
        ULONG old;
        SIZE_T protect=mode==PAGE_NOACCESS?bytes:skip;
        if(NtProtectVirtualMemory(SELF,&base,&protect,PAGE_NOACCESS,&old)<0){
            NtUnmapViewOfSection(SELF,r->base);
            return fail(EACCES);
        }
    }
    return 0;
}

void *mmap(void *hint,size_t n,int prot,int flags,int fd,off_t offset)
{
    (void)hint;
    int kind=flags&~MAP_ANONYMOUS;
    if((kind!=MAP_SHARED && kind!=MAP_PRIVATE) || offset<0 || (offset&MASK) ||
       ((flags&MAP_ANONYMOUS) && (fd!=-1 || offset))){
        errno=EINVAL;
        return MAP_FAILED;
    }
    ULONG mode=protection(prot);
    size_t len=n;
    if(!mode || !(n=rounded(n))) return MAP_FAILED;
    Range *r=malloc(sizeof *r);
    if(!r) return MAP_FAILED;
    r->flags=flags;
    r->allocation=flags==(MAP_PRIVATE|MAP_ANONYMOUS);
    if(r->allocation){
        void *base=NULL;
        if(NtAllocateVirtualMemory(SELF,&base,0,&n,MEM_RESERVE|MEM_COMMIT,mode)<0){
            free(r);
            errno=ENOMEM;
            return MAP_FAILED;
        }
        r->start=(uintptr_t)base;
        r->end=r->start+n;
        r->base=base;
        r->writable=1;
    }else if(section_view(r,len,mode,fd,offset)){
        free(r);
        return MAP_FAILED;
    }
    r->next=ranges;
    ranges=r;
    return (void *)r->start;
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
    if(!mode) return -1;
    Range **link=find_range(p,&n);
    if(!link) return -1;
    if(mode==PAGE_READWRITE){
        if(!(*link)->writable) return fail(EACCES);
        if((*link)->flags==MAP_PRIVATE && !(*link)->allocation) mode=PAGE_WRITECOPY;
    }
    return NtProtectVirtualMemory(SELF,&p,&n,mode,&old)<0?fail(EACCES):0;
}

int msync(void *p,size_t n,int flags)
{
    if(flags!=MS_SYNC && flags!=MS_ASYNC) return fail(EINVAL);
    Range **link=find_range(p,&n);
    if(!link) return -1;
    if((*link)->flags!=MAP_SHARED) return 0;
    IO_STATUS_BLOCK io;
    return NtFlushVirtualMemory(SELF,&p,&n,&io)<0?fail(EIO):0;
}

int munmap(void *p,size_t n)
{
    Range **link=find_range(p,&n);
    if(!link) return -1;
    Range *r=*link;
    uintptr_t a=(uintptr_t)p,b=a+n;
    int whole=a==r->start && b==r->end;
    if(!whole && r->flags!=(MAP_PRIVATE|MAP_ANONYMOUS)) return fail(ENOTSUP);
    if(!r->allocation){
        if(NtUnmapViewOfSection(SELF,r->base)<0) return fail(EINVAL);
        *link=r->next;
        free(r);
        return 0;
    }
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
