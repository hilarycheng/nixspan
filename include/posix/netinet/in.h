#pragma once
#include <sys/socket.h>

typedef uint16_t in_port_t;
typedef uint32_t in_addr_t;
#define IPPROTO_IP 0
#define IPPORT_RESERVED 1024
#define IN_LOOPBACKNET 127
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

#define IPPROTO_IPV6 41
#define IP_TTL 4
#define IP_MULTICAST_IF 9
#define IP_MULTICAST_TTL 10
#define IP_MULTICAST_LOOP 11
#define IP_ADD_MEMBERSHIP 12
#define IP_DROP_MEMBERSHIP 13
#define IPV6_UNICAST_HOPS 4
#define IPV6_MULTICAST_IF 9
#define IPV6_MULTICAST_HOPS 10
#define IPV6_MULTICAST_LOOP 11
#define IPV6_ADD_MEMBERSHIP 12
#define IPV6_DROP_MEMBERSHIP 13
#define IPV6_V6ONLY 27
struct ip_mreq { struct in_addr imr_multiaddr,imr_interface; };
struct ipv6_mreq { struct in6_addr ipv6mr_multiaddr; unsigned int ipv6mr_interface; };
