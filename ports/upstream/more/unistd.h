#pragma once
#include_next <unistd.h>
ssize_t rt_read_tty(int,void *,size_t);
#undef read
static inline ssize_t pager_read(int fd,void *buf,size_t count)
{
    return fd==STDERR_FILENO ? rt_read_tty(fd,buf,count) : nx_read(fd,buf,count);
}
#define read pager_read
