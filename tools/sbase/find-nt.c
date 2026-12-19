#include <dirent.h>
#include "util.h"

/* Upstream keeps one directory open per recursive call. */
static unsigned depth;
DIR *find_opendir(const char *path)
{
    if(depth>=64) eprintf("directory nesting limit reached: %s\n",path);
    DIR *dir=opendir(path);
    if(dir) ++depth;
    return dir;
}

int find_closedir(DIR *dir)
{
    --depth;
    return closedir(dir);
}
