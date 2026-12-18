#define _CRT_SECURE_NO_WARNINGS
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>
#include "metrics.h"
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)
static Samples samples;
static int same(const char *a,const char *b)
{
    if(!a || !b) return 0;
    while(*a && *a==*b){a++;b++;}
    return *a==*b;
}

static int valid_args(int argc,char **argv)
{
    return argc==6 && argv[0] && !argv[6] && same(argv[1],"two words") &&
        same(argv[2],"") && same(argv[3],"a\"b") && same(argv[4],"end\\") &&
        same(argv[5],"\u6e2c\u8a66");
}

int main(int argc,char **argv)
{
    CHECK(valid_args(argc,argv));
    CHECK(!setenv("NX_TEST","one",1) && !setenv("NX_TEST","two",0));
    CHECK(same(getenv("NX_TEST"),"one"));
    CHECK(setenv("bad=name","x",1)<0 && errno==EINVAL);
    CHECK(!setenv("NX_EMPTY","",1) && same(getenv("NX_EMPTY"),""));
    CHECK(!unsetenv("NX_EMPTY") && !getenv("NX_EMPTY"));
    pid_t child=fork();
    CHECK(child>=0);
    if(!child) _exit(setenv("NX_TEST","child",1) || !same(getenv("NX_TEST"),"child"));
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(same(getenv("NX_TEST"),"one"));
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            uint64_t start=now_ns();
            for(int j=0;j<256;j++){
                if(k) CHECK(valid_args(argc,argv));
                else CHECK(same(getenv("NX_TEST"),"one"));
            }
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[k][i]=end-start;
        }
    }
    return publish(&samples);
}
