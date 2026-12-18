#include <unistd.h>
#include <sys/wait.h>
#include "metrics.h"

#ifdef ALLOC_BENCH
#include <stdlib.h>
#include <sys/mman.h>

static int run(int mapping)
{
    if(mapping){
        volatile unsigned char *m=mmap(NULL,65536,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(m==MAP_FAILED) return 1;
        for(int i=0;i<65536;i+=4096) m[i]=1;
        return munmap((void *)m,65536);
    }
    for(int i=0;i<256;i++){
        volatile unsigned char *p=malloc(256);
        if(!p) return 2;
        *p=1;
        free((void *)p);
    }
    return 0;
}
#else
static int run(int transfer)
{
    int f[2]={-1,-1};
    if(transfer && pipe(f)) return 1;
    pid_t child=fork();
    if(child<0) return 2;
    if(!child){
        if(transfer && (close(f[0]) || write(f[1],"x",1)!=1 || close(f[1]))) _exit(3);
        _exit(42);
    }
    int status;
    char c;
    int bad=transfer && (close(f[1]) || read(f[0],&c,1)!=1 || c!='x' || close(f[0]));
    if(waitpid(child,&status,0)!=child || !WIFEXITED(status) || WEXITSTATUS(status)!=42) return 4;
    return bad?5:0;
}

#endif

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    static Samples result;
    for(int i=-WARMUP;i<SAMPLES;++i){
        for(int k=0;k<CASES;++k){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            int rc=run(which);
            uint64_t stop=now_ns();
            if(rc) return rc;
            if(!start || stop<=start) return 6;
            if(i>=0) result.ns[which][i]=stop-start;
        }
    }
    return publish(&result);
}
