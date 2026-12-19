#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include "util.h"

/* ls enters each directory before reading it. Omit the inaccessible parent
 * only at the confined root. Keep the runtime's path checks intact. */
struct dirent *ls_readdir(DIR *dir)
{
    struct dirent *entry;
    while((entry=readdir(dir))){
        if(strcmp(entry->d_name,"..")) break;
        struct stat parent;
        if(!lstat("..",&parent) || errno!=EACCES) break;
    }
    return entry;
}

/* ls saves cwd once per descent and restores it from that same buffer. */
static char *saved[64];
static size_t depth;
char *ls_getcwd(char *buf,size_t len)
{
    if(depth>=LEN(saved)) eprintf("directory nesting limit reached\n");
    char *result=getcwd(buf,len);
    if(result) saved[depth++]=result;
    return result;
}

int ls_chdir(const char *path)
{
    if(depth && saved[depth-1]==path) --depth;
    return chdir(path);
}
