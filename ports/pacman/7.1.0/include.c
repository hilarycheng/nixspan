/* The single-root, offline configuration has no includes. Never search
   user-controlled files, fallback paths or other mounts for extra mirrors. */
#include <glob.h>
int glob(const char *pattern,int flags,int (*error)(const char *,int),glob_t *out)
{
    (void)pattern;
    (void)flags;
    (void)error;
    *out=(glob_t){0};
    return GLOB_ABORTED;
}
void globfree(glob_t *out){*out=(glob_t){0};}
