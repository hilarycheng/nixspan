#include <string.h>
#include <time.h>
#include <stdio.h>

int nx_command(int argc,const char *const argv[],char output[32])
{
    if(argc==1 && !strcmp(argv[0],"true")) return 0;
    if(argc!=3 || strcmp(argv[0],"date") || strcmp(argv[1],"-u") || strcmp(argv[2],"+%s")) return -1;
    time_t now=time(NULL);
    if(now<0) return -1;
    int n=snprintf(output,32,"%lld\n",(long long)now);
    return n>0 && n<32?n:-1;
}
