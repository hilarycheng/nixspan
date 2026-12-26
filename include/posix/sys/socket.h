#pragma once
#include <stdint.h>
#include <sys/types.h>
#include <sys/uio.h>

typedef uint16_t sa_family_t;
typedef unsigned int socklen_t;
#define AF_UNSPEC 0
#define AF_UNIX 1
#define PF_UNIX AF_UNIX
#define AF_INET 2
#define AF_INET6 23
#define PF_UNSPEC AF_UNSPEC
#define MSG_NOSIGNAL 0x4000
#define PF_INET AF_INET
#define PF_INET6 AF_INET6
#define SO_ERROR 0x1007
#define SO_TYPE 0x1008
#define SO_REUSEADDR 4
#define SOMAXCONN 16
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
struct msghdr {
    void *msg_name;
    socklen_t msg_namelen;
    struct iovec *msg_iov;
    size_t msg_iovlen;
    void *msg_control;
    size_t msg_controllen;
    int msg_flags;
};

int socket(int,int,int);
int socketpair(int,int,int,int [2]);
int connect(int,const struct sockaddr *,socklen_t);
int shutdown(int,int);
int bind(int,const struct sockaddr *,socklen_t);
int listen(int,int);
int accept(int,struct sockaddr *,socklen_t *);
int getsockname(int,struct sockaddr *,socklen_t *);
int getpeername(int,struct sockaddr *,socklen_t *);
int getsockopt(int,int,int,void *,socklen_t *);
int setsockopt(int,int,int,const void *,socklen_t);
ssize_t send(int,const void *,size_t,int);
ssize_t recv(int,void *,size_t,int);
ssize_t sendmsg(int,const struct msghdr *,int);
ssize_t recvmsg(int,struct msghdr *,int);
