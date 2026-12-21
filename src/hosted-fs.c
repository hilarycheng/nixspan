#include "internal.h"
#include <fcntl.h>
#include <stdarg.h>

#include "core/mount.h"
HANDLE rt_root;
NsMounts rt_mounts;
HANDLE rt_anchors[NS_MOUNTS+1];

HANDLE nx_port_open(const char *name,char mode)
{
    int flags;
    switch(mode){
    case 'r': flags=O_RDONLY; break;
    case 'w': flags=O_WRONLY|O_CREAT|O_TRUNC; break;
    case 'a': flags=O_WRONLY|O_CREAT|O_APPEND; break;
    default: errno=EINVAL; return INVALID_HANDLE_VALUE;
    }
    HANDLE h;
    return rt_open_regular(name,flags,&h)==0?h:INVALID_HANDLE_VALUE;
}

/* Only non-inheritable descriptors are supported. */
int nx_set_cloexec(int);
int fcntl(int fd,int op,...)
{
    va_list ap;
    if(op!=F_SETFD) return fail(ENOTSUP);
    if(fd<0) return fail(EBADF);
    va_start(ap,op);
    int flags=va_arg(ap,int);
    va_end(ap);
    return flags==FD_CLOEXEC?nx_set_cloexec(fd):fail(ENOTSUP);
}
