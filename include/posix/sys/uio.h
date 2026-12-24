#pragma once
#include <stddef.h>
#include <sys/types.h>

struct iovec {
    void *iov_base;
    size_t iov_len;
};

#define IOV_MAX 1024
ssize_t readv(int,const struct iovec *,int);
ssize_t writev(int,const struct iovec *,int);
