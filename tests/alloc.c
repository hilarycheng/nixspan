#ifdef NATIVE
#include "internal.h"
API NtQueryVirtualMemory(HANDLE,PVOID,ULONG,PVOID,SIZE_T,PSIZE_T);
size_t rt_heap_live(void);
static int state(void *p,ULONG expected,ULONG prot)
{
    MEMORY_BASIC_INFORMATION info;
    return NtQueryVirtualMemory((HANDLE)(LONG_PTR)-1,p,0,&info,sizeof info,NULL)>=0 &&
           info.State==expected && (!prot || info.Protect==prot);
}
#endif
#ifndef NATIVE
#include <stdio.h>
#endif
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef NATIVE
#define ALIGNMENT 16
#else
#define ALIGNMENT _Alignof(max_align_t)
#endif
#define BLOCK 65536
#define RW (PROT_READ|PROT_WRITE)
#define ANON (MAP_PRIVATE|MAP_ANONYMOUS)
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    volatile size_t huge=SIZE_MAX;
    errno=0;
    CHECK(!calloc(huge,2));
#ifdef NATIVE
    CHECK(errno==ENOMEM);
#else
    if(errno!=ENOMEM) fprintf(stderr,"calloc overflow: errno=%d expected=%d\n",errno,ENOMEM);
#endif
    unsigned char *p=calloc(128,1);
    CHECK(p && (uintptr_t)p%ALIGNMENT==0);
    for(int i=0;i<128;i++) CHECK(!p[i]);
    p[0]=41;
    CHECK(!realloc(p,huge) && p[0]==41);
    p=realloc(p,BLOCK);
    CHECK(p && p[0]==41);
    unsigned char *m=mmap(NULL,BLOCK,RW,ANON,-1,0);
    CHECK(m!=MAP_FAILED && !m[0]);
    m[0]=42;
    CHECK(!mprotect(m,BLOCK,PROT_READ));
#ifdef NATIVE
    CHECK(state(m,MEM_COMMIT,PAGE_READONLY));
    CHECK(mprotect(m,BLOCK,PROT_EXEC)==-1 && errno==EACCES);
    CHECK(mprotect(m+1,1,RW)==-1);
    CHECK(munmap(m,BLOCK+1)==-1);
    CHECK(mmap(m,BLOCK,RW,ANON|MAP_FIXED,-1,0)==MAP_FAILED);
    CHECK(mmap(NULL,huge,RW,ANON,-1,0)==MAP_FAILED);
    CHECK(mmap(NULL,0,RW,ANON,-1,0)==MAP_FAILED);
    CHECK(!mprotect(m,BLOCK,PROT_NONE) && state(m,MEM_COMMIT,PAGE_NOACCESS));
    CHECK(!mprotect(m,BLOCK,PROT_READ));
#endif
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        if(p[0]!=41 || m[0]!=42 || mprotect(m,BLOCK,RW)) _exit(1);
        p[0]=11;
        m[0]=12;
        unsigned char *q=realloc(p,BLOCK*2);
        if(!q || q[0]!=11 || m[0]!=12) _exit(2);
        free(q);
        _exit(munmap(m,BLOCK)?3:0);
    }
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(p[0]==41 && m[0]==42);
    free(p);
    CHECK(!munmap(m,BLOCK));
    for(int i=0;i<256;i++){
        void *q=realloc(NULL,97);
        CHECK(q);
        free(q);
        m=mmap(NULL,3*BLOCK,RW,ANON,-1,0);
        CHECK(m!=MAP_FAILED);
        CHECK(!munmap(m+BLOCK,BLOCK));
#ifdef NATIVE
        CHECK(state(m+BLOCK,MEM_RESERVE,0));
        CHECK(mprotect(m,3*BLOCK,RW)==-1);
#endif
        m[0]=1;
        m[2*BLOCK]=2;
        CHECK(!munmap(m,BLOCK) && !munmap(m+2*BLOCK,BLOCK));
#ifdef NATIVE
        CHECK(state(m,MEM_FREE,0) && !rt_heap_live());
#endif
    }
    free(NULL);
    return 0;
}
