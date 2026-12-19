#include <string.h>

/* Reject dot operands before upstream recurse() can visit their contents. */
static void check_operand(char *name)
{
    size_t n=strlen(name);
    while(n && (name[n-1]=='/' || name[n-1]=='\\')) --n;
    size_t start=n;
    while(start && name[start-1]!='/' && name[start-1]!='\\') --start;
    if(!n || (name[start]=='.' && (n-start==1 || (n-start==2 && name[start+1]=='.'))))
        eprintf("refusing to remove %s\n",name);
    struct stat target,cwd;
    if(!lstat(name,&target) && S_ISDIR(target.st_mode)){
        if(stat(".",&cwd)<0 || (target.st_dev==cwd.st_dev && target.st_ino==cwd.st_ino))
            eprintf("refusing to remove %s\n",name);
        name[n]=0;
    }
}
