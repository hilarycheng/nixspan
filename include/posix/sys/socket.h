#pragma once
#include <stddef.h>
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

/* Control buffer layout only. Ordinary streams cannot send descriptors.
   Keep SCM_RIGHTS private to ports that need to parse that message type. */
struct cmsghdr { size_t cmsg_len; int cmsg_level,cmsg_type; };
#define CMSG_ALIGN(n) (((size_t)(n)+sizeof(size_t)-1)&~(sizeof(size_t)-1))
#define CMSG_LEN(n) (CMSG_ALIGN(sizeof(struct cmsghdr))+(n))
#define CMSG_SPACE(n) (CMSG_ALIGN(sizeof(struct cmsghdr))+CMSG_ALIGN(n))
#define CMSG_DATA(h) ((unsigned char *)(h)+CMSG_LEN(0))

static inline struct cmsghdr *nx_cmsg_first(const struct msghdr *msg)
{
    if(msg->msg_controllen<sizeof(struct cmsghdr) ||
       (uintptr_t)msg->msg_control%_Alignof(struct cmsghdr)) return NULL;
    return (struct cmsghdr *)msg->msg_control;
}

static inline struct cmsghdr *nx_cmsg_next(const struct msghdr *msg,const struct cmsghdr *c)
{
    if(!msg->msg_control || !c) return NULL;
    uintptr_t pos=(uintptr_t)c,base=(uintptr_t)msg->msg_control;
    if(pos<base || pos-base>msg->msg_controllen || pos%_Alignof(struct cmsghdr)) return NULL;
    size_t left=msg->msg_controllen-(pos-base);
    if(left<sizeof *c || c->cmsg_len<sizeof *c || c->cmsg_len>left-sizeof *c) return NULL;
    size_t step=CMSG_ALIGN(c->cmsg_len);
    if(step<c->cmsg_len || step>left-sizeof *c || step>UINTPTR_MAX-pos) return NULL;
    return (struct cmsghdr *)(pos+step);
}
#define CMSG_FIRSTHDR(m) nx_cmsg_first(m)
#define CMSG_NXTHDR(m,c) nx_cmsg_next((m),(c))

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

#define MSG_PEEK 2
#define MSG_TRUNC 32
#define SO_BROADCAST 32
#define SO_LINGER 128
#define SO_SNDBUF 4097
#define SO_RCVBUF 4098
#define SO_SNDTIMEO 4101
#define SO_RCVTIMEO 4102
struct linger { int l_onoff,l_linger; };
ssize_t sendto(int,const void *,size_t,int,const struct sockaddr *,socklen_t);
ssize_t recvfrom(int,void *,size_t,int,struct sockaddr *,socklen_t *);
