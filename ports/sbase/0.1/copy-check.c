#include <sys/stat.h>
#include <string.h>
#include "fs.h"
#include "util.h"

typedef int (*operation)(const char *,const char *,int);
void upstream_fnck(const char *,const char *,operation,int);

/* Reject destinations inside the source tree before cp creates any directory.
 * Use volume and file IDs so case aliases and directory links compare correctly. */
static int inside(const struct stat *source,const char *dest)
{
    static char path[PATH_MAX];
    size_t n=estrlcpy(path,dest,sizeof path);
    for(;;){
        struct stat st;
        if(!stat(n?path:".",&st) && st.st_dev==source->st_dev && st.st_ino==source->st_ino)
            return 1;
        if(!n) return 0;
        while(n && path[n-1]!='/' && path[n-1]!='\\') --n;
        while(n && (path[n-1]=='/' || path[n-1]=='\\')) --n;
        path[n]=0;
    }
}

void fnck(const char *a,const char *b,operation fn,int depth)
{
    if(fn==cp){
        if(cp_pflag || cp_aflag) eprintf("preserving Unix ownership and mode is unsupported\n");
        struct stat source;
        if(depth>=64)
            eprintf("directory nesting limit reached: %s\n",a);
        if(!stat(a,&source) && S_ISDIR(source.st_mode) && inside(&source,b))
            eprintf("cannot copy %s into itself\n",a);
    }
    upstream_fnck(a,b,fn,depth);
}
