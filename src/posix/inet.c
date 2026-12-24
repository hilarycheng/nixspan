#include <arpa/inet.h>
#include <errno.h>
#include <string.h>

/* Native x64 has little-endian integers and a single calling convention. */
uint16_t htons(uint16_t n){return __builtin_bswap16(n);}
uint16_t ntohs(uint16_t n){return htons(n);}
uint32_t htonl(uint32_t n){return __builtin_bswap32(n);}
uint32_t ntohl(uint32_t n){return htonl(n);}

typedef union { struct in_addr v4; struct in6_addr v6; } Address;
extern int RtlIpv4StringToAddressA(const char *,unsigned char,const char **,struct in_addr *);
extern int RtlIpv6StringToAddressA(const char *,const char **,struct in6_addr *);
extern char *RtlIpv4AddressToStringA(const struct in_addr *,char *);
extern char *RtlIpv6AddressToStringA(const struct in6_addr *,char *);

static size_t address_size(int family)
{
    if(family==AF_INET) return sizeof(struct in_addr);
    if(family==AF_INET6) return sizeof(struct in6_addr);
    errno=EAFNOSUPPORT;
    return 0;
}

int inet_pton(int family,const char *text,void *dst)
{
    size_t n=address_size(family);
    if(!n) return -1;
    Address tmp;
    const char *end=NULL;
    int status=family==AF_INET ? RtlIpv4StringToAddressA(text,1,&end,&tmp.v4)
                               : RtlIpv6StringToAddressA(text,&end,&tmp.v6);
    if(status || !end || *end) return 0;
    memcpy(dst,&tmp,n);
    return 1;
}

const char *inet_ntop(int family,const void *src,char *dst,socklen_t size)
{
    size_t n=address_size(family);
    if(!n) return NULL;
    Address tmp;
    memcpy(&tmp,src,n);
    char text[INET6_ADDRSTRLEN];
    char *end=family==AF_INET ? RtlIpv4AddressToStringA(&tmp.v4,text)
                              : RtlIpv6AddressToStringA(&tmp.v6,text);
    if(!end || (size_t)(end-text)>=size){
        errno=ENOSPC;
        return NULL;
    }
    memcpy(dst,text,(size_t)(end-text)+1);
    return dst;
}
