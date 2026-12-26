#pragma once
#include <sys/socket.h>

typedef uint16_t in_port_t;
typedef uint32_t in_addr_t;
#define IPPROTO_IP 0
#define IP_TOS 3
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define INET_ADDRSTRLEN 16
#define INET6_ADDRSTRLEN 46
#define INADDR_ANY 0U
#define INADDR_LOOPBACK 0x7f000001U
#define INADDR_NONE 0xffffffffU
#define INADDR_BROADCAST 0xffffffffU

struct in_addr { in_addr_t s_addr; };
struct in6_addr { unsigned char s6_addr[16]; };
static inline int IN6_IS_ADDR_V4MAPPED(const struct in6_addr *a)
{
    for(int i=0;i<10;i++) if(a->s6_addr[i]) return 0;
    return a->s6_addr[10]==255 && a->s6_addr[11]==255;
}
static inline int IN6_IS_ADDR_LINKLOCAL(const struct in6_addr *a)
{
    return a->s6_addr[0]==0xfe && (a->s6_addr[1]&0xc0)==0x80;
}
struct sockaddr_in {
    sa_family_t sin_family;
    in_port_t sin_port;
    struct in_addr sin_addr;
    unsigned char sin_zero[8];
};
struct sockaddr_in6 {
    sa_family_t sin6_family;
    in_port_t sin6_port;
    uint32_t sin6_flowinfo;
    struct in6_addr sin6_addr;
    uint32_t sin6_scope_id;
};

uint16_t htons(uint16_t);
uint16_t ntohs(uint16_t);
uint32_t htonl(uint32_t);
uint32_t ntohl(uint32_t);
