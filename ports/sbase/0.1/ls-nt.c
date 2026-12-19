#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include "util.h"

/* Use only the fixed palette. Never emit an environment string as VT. */
int ls_use_color(void)
{
    const char *enable=getenv("CLICOLOR"),*term=getenv("TERM"),*disable=getenv("NO_COLOR");
    return enable && !strcmp(enable,"1") && term && *term && strcmp(term,"dumb") &&
        !(disable && *disable) && isatty(STDOUT_FILENO);
}

/* ls enters each directory before reading it. Omit the inaccessible parent
 * only at the confined root. Keep the runtime's path checks intact. */
struct dirent *ls_readdir(DIR *dir)
{
    for(;;){
        errno=0;
        struct dirent *entry=readdir(dir);
        if(!entry){
            if(errno) eprintf("readdir:");
            return NULL;
        }
        if(strcmp(entry->d_name,"..")) return entry;
        int root=nixspan_cwd_is_root();
        if(root<0) eprintf("getcwd:");
        if(!root) return entry;
    }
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
