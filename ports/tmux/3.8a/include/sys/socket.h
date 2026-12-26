#pragma once
#include_next <sys/socket.h>
#include <sys/uio.h>
#include <stddef.h>

struct cmsghdr {size_t cmsg_len;int cmsg_level,cmsg_type;};
#define SCM_RIGHTS 1
#define CMSG_ALIGN(n) (((size_t)(n)+sizeof(size_t)-1)&~(sizeof(size_t)-1))
#define CMSG_LEN(n) (CMSG_ALIGN(sizeof(struct cmsghdr))+(n))
#define CMSG_SPACE(n) (CMSG_ALIGN(sizeof(struct cmsghdr))+CMSG_ALIGN(n))
#define CMSG_DATA(h) ((unsigned char *)(h)+CMSG_LEN(0))
#define CMSG_FIRSTHDR(m) ((m)->msg_controllen>=sizeof(struct cmsghdr)?(struct cmsghdr *)(m)->msg_control:NULL)
static inline struct cmsghdr *CMSG_NXTHDR(const struct msghdr *m,const struct cmsghdr *c)
{
    uintptr_t off=(uintptr_t)c-(uintptr_t)m->msg_control;
    if(off>m->msg_controllen || m->msg_controllen-off<sizeof *c || c->cmsg_len<sizeof *c ||
       c->cmsg_len>m->msg_controllen-off-sizeof *c) return NULL;
    size_t n=CMSG_ALIGN(c->cmsg_len);
    if(n<c->cmsg_len || n>m->msg_controllen-off-sizeof *c) return NULL;
    return (struct cmsghdr *)((unsigned char *)m->msg_control+off+n);
}
ssize_t sendmsg(int,const struct msghdr *,int);
ssize_t recvmsg(int,struct msghdr *,int);
