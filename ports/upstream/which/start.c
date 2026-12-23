#include "internal.h"

int which_main(int,char **);

/* Match the shell's /bin view only inside a pool-backed command. */
int main(int argc,char **argv)
{
    if(rt_tool_lookup()) return 1;
    return which_main(argc,argv);
}
