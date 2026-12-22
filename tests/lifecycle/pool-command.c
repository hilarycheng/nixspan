#include <unistd.h>
#ifdef NX_POOL_CHILD
#include "child.h"
#include "pool-clock.h"
#endif
#include "../../src/worker-command.c"

int main(int argc,char **argv)
{
    char out[32];
    int n=nx_command(argc,(const char *const *)argv,out);
    if(n<0 || (n && write(1,out,(size_t)n)!=n)) return 1;
#ifdef NX_POOL_CHILD
    if(n){
        ChildClock times={life_ticks[4],life_ticks[5],life_ticks[0],life_ticks[1],
                          life_ticks[2],life_ticks[3],life_counter(),0,0};
        if(write(1,&times,sizeof times)!=(int)sizeof times) return 1;
    }
#endif
    return 0;
}
