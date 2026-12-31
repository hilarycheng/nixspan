/* Private test prefix only. Launch the probe via the normal worker lease. */
#include <unistd.h>
int main(int argc,char **argv)
{
    if(argc<3) return 125;
    char *args[]={"netprobe","session",argv[argc-1],NULL};
    execvp("/bin/netprobe",args);
    return 126;
}
