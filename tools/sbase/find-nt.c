#include <dirent.h>
#include <pwd.h>
#include <grp.h>
#include "util.h"

/* Keep these failures private to find. NT metadata has no Unix ownership. */
struct passwd *getpwnam(const char *s){(void)s;eprintf("Unix users are unsupported\n");}
struct passwd *getpwuid(uid_t id){(void)id;eprintf("Unix users are unsupported\n");}
struct group *getgrnam(const char *s){(void)s;eprintf("Unix groups are unsupported\n");}
struct group *getgrgid(gid_t id){(void)id;eprintf("Unix groups are unsupported\n");}
mode_t parsemode(const char *s,mode_t mask,mode_t mode)
{
    (void)s;(void)mask;(void)mode;
    eprintf("Unix modes are unsupported\n");
}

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
