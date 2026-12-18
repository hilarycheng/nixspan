#include <unistd.h>
#include <sys/wait.h>
#include "metrics.h"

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

int main(void)
{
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
