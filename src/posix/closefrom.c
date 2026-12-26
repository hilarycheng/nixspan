#include <errno.h>
#include <unistd.h>

int getdtablesize(void){return (int)sysconf(_SC_OPEN_MAX);}

void closefrom(int low)
{
    int saved=errno;
    int limit=getdtablesize();
    for(int i=low<0?0:low;i<limit;i++) (void)close(i);
    errno=saved;
}
