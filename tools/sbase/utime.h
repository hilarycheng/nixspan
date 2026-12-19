#pragma once
/* sbase includes utime.h but uses the nanosecond interfaces in sys/stat.h. */
#include <sys/stat.h>
#include <errno.h>

/* No device nodes or Unix identity mapping on this filesystem. */
static inline int mknod(const char *p,mode_t mode,dev_t device)
{
    (void)p;(void)mode;(void)device;
    errno=ENOTSUP;
    return -1;
}
static inline int chown(const char *p,uid_t uid,gid_t gid)
{
    (void)p;(void)uid;(void)gid;
    errno=ENOTSUP;
    return -1;
}
static inline int lchown(const char *p,uid_t uid,gid_t gid){return chown(p,uid,gid);}
static inline int chmod(const char *p,mode_t mode)
{
    (void)p;(void)mode;
    errno=ENOTSUP;
    return -1;
}
