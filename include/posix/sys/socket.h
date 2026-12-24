#pragma once
#include <stdint.h>
#include <sys/types.h>

typedef uint16_t sa_family_t;
typedef unsigned int socklen_t;
#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 23
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOL_SOCKET 65535
#define SO_KEEPALIVE 8
#define SHUT_RD 0
#define SHUT_WR 1
#define SHUT_RDWR 2

struct sockaddr { sa_family_t sa_family; char sa_data[14]; };
struct sockaddr_storage {
    sa_family_t ss_family;
    unsigned char __pad[118];
    uint64_t __align;
};

int socket(int,int,int);
int connect(int,const struct sockaddr *,socklen_t);
int shutdown(int,int);
int setsockopt(int,int,int,const void *,socklen_t);
ssize_t send(int,const void *,size_t,int);
ssize_t recv(int,void *,size_t,int);
