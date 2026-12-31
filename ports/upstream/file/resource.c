#include <config.h>
#include <stdlib.h>
#include <time.h>
#include "magic.h"

/* Package the matching compiled database in the module. Preserve -m and MAGIC. */
static _Alignas(8) unsigned char database[]={
#embed "magic.mgc"
};

int nx_magic_load(magic_t ms,const char *name)
{
    if(name || getenv("MAGIC")) return magic_load(ms,name);
    void *data=database;
    size_t size=sizeof database;
    return magic_load_buffers(ms,&data,&size,1);
}

char *asctime_r(const struct tm *value,char *dst)
{
    return strftime(dst,26,"%a %b %e %H:%M:%S %Y\n",value)?dst:NULL;
}

char *ctime_r(const time_t *value,char *dst)
{
    struct tm when;
    return localtime_r(value,&when)?asctime_r(&when,dst):NULL;
}
