#include <unistd.h>
#include "../../src/worker-command.c"

int main(int argc,char **argv)
{
    char out[32];
    int n=nx_command(argc,(const char *const *)argv,out);
    return n<0 || (n && write(1,out,(size_t)n)!=n);
}
